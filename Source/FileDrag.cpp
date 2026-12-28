#include "FileDrag.h"
#include <atomic>
#include <cstring>
#include <cwchar>
#include <memory>
#include <thread>

namespace { bool active = false; }   // solo hilo de la interfaz

int FileDrag::variant = 0;
unsigned long FileDrag::uiThread = 0;
bool FileDrag::isActive() { return active; }

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
 #include <shellapi.h>

namespace
{
    // El mismo objeto que usa el Explorador, con todos los formatos que un programa puede pedir.
    IDataObject* shellObjectFor (const juce::File& file)
    {
        IDataObject* data = nullptr;
        PIDLIST_ABSOLUTE full = nullptr;
        if (FAILED (SHParseDisplayName (file.getFullPathName().toWideCharPointer(), nullptr, &full, 0, nullptr))) return nullptr;
        IShellFolder* folder = nullptr;
        PCUITEMID_CHILD child = nullptr;
        if (SUCCEEDED (SHBindToParent (full, IID_PPV_ARGS (&folder), &child)))
        {
            folder->GetUIObjectOf (nullptr, 1, &child, IID_IDataObject, nullptr, reinterpret_cast<void**> (&data));
            folder->Release();
        }
        CoTaskMemFree (full);
        return data;
    }
}

namespace
{
    bool buttonDown() { return (GetAsyncKeyState (GetSystemMetrics (SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0; }

    // Sigue mientras el botón esté apretado de verdad. El que trae Windows (SHDoDragDrop con nullptr) mira el teclado
    // de su hilo, y en un hilo nuevo cancela el arrastre desde el principio.
    struct DropSource : IDropSource
    {
        HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
        {
            if (id == IID_IUnknown || id == IID_IDropSource) { *out = this; AddRef(); return S_OK; }
            *out = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override { const auto n = --refs; if (n == 0) delete this; return n; }
        HRESULT STDMETHODCALLTYPE QueryContinueDrag (BOOL escape, DWORD) override { return escape ? DRAGDROP_S_CANCEL : buttonDown() ? S_OK : DRAGDROP_S_DROP; }
        HRESULT STDMETHODCALLTYPE GiveFeedback (DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

        virtual ~DropSource() = default;
        std::atomic<ULONG> refs { 1 };
    };

    // Solo la ruta del archivo (CF_HDROP), como hace JUCE.
    struct PathData : IDataObject
    {
        explicit PathData (const juce::String& p) : path (p) {}
        FORMATETC format { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        bool matches (const FORMATETC* f) const { return f != nullptr && f->cfFormat == CF_HDROP && (f->tymed & TYMED_HGLOBAL) != 0 && f->dwAspect == DVASPECT_CONTENT; }

        HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
        {
            if (id == IID_IUnknown || id == IID_IDataObject) { *out = this; AddRef(); return S_OK; }
            *out = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override { const auto n = --refs; if (n == 0) delete this; return n; }
        HRESULT STDMETHODCALLTYPE GetData (FORMATETC* f, STGMEDIUM* m) override
        {
            if (! matches (f) || m == nullptr) return DV_E_FORMATETC;
            const auto* text = path.toWideCharPointer();
            const size_t bytes = (std::wcslen (text) + 2) * sizeof (wchar_t);   // la lista termina con dos ceros
            auto mem = GlobalAlloc (GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof (DROPFILES) + bytes);
            if (mem == nullptr) return E_OUTOFMEMORY;
            auto* d = static_cast<DROPFILES*> (GlobalLock (mem));
            d->pFiles = sizeof (DROPFILES);
            d->fWide = TRUE;
            std::memcpy (d + 1, text, bytes - sizeof (wchar_t));
            GlobalUnlock (mem);
            m->tymed = TYMED_HGLOBAL;
            m->hGlobal = mem;
            m->pUnkForRelease = nullptr;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE QueryGetData (FORMATETC* f) override { return matches (f) ? S_OK : DV_E_FORMATETC; }
        HRESULT STDMETHODCALLTYPE EnumFormatEtc (DWORD dir, IEnumFORMATETC** e) override { return dir == DATADIR_GET ? SHCreateStdEnumFmtEtc (1, &format, e) : E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc (FORMATETC*, FORMATETC* o) override { o->ptd = nullptr; return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE GetDataHere (FORMATETC*, STGMEDIUM*) override { return DATA_E_FORMATETC; }
        HRESULT STDMETHODCALLTYPE SetData (FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE DAdvise (FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE DUnadvise (DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE EnumDAdvise (IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

        virtual ~PathData() = default;
        juce::String path;
        std::atomic<ULONG> refs { 1 };
    };

    // El arrastre completo, en su propio hilo. Windows no regresa hasta que el otro programa termina de recibir
    // el archivo, y FL puede tener abierta su ventana de "Import MIDI": aquí esa espera no congela el plugin.
    // Un hilo nuevo cada vez: si uno se queda esperando, el siguiente arrastre sale igual.
    void dragOnThisThread (const juce::File& file, std::atomic<int>& result)
    {
        const bool ole = SUCCEEDED (OleInitialize (nullptr));
        bool dropped = false;
        if (IDataObject* data = (FileDrag::variant & 2) != 0 ? shellObjectFor (file) : new PathData (file.getFullPathName()))
        {
            const DWORD ui = FileDrag::uiThread;
            if ((FileDrag::variant & 4) != 0) { MSG m; PeekMessageW (&m, nullptr, 0, 0, PM_NOREMOVE); AttachThreadInput (GetCurrentThreadId(), ui, TRUE); }
            DWORD effect = DROPEFFECT_NONE;
            auto* source = new DropSource();
            dropped = DoDragDrop (data, source, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect) == DRAGDROP_S_DROP && effect != DROPEFFECT_NONE;
            source->Release();
            if ((FileDrag::variant & 4) != 0) AttachThreadInput (GetCurrentThreadId(), ui, FALSE);
            data->Release();
        }
        if (ole) OleUninitialize();
        result = dropped ? 1 : 0;
    }

    // Vigila desde la interfaz: al soltar el botón la ventana regresa enseguida, aunque el otro programa siga ocupado.
    struct Watcher : private juce::Timer
    {
        Watcher (juce::Component* source, std::function<void (bool)> d) : done (std::move (d))
        {
            host = dynamic_cast<juce::Component*> (source->findParentComponentOfClass<FileDrag::Host>());
            if (auto* h = dynamic_cast<FileDrag::Host*> (host.getComponent())) h->fileDragStarted();
            startTimer (50);
        }

        void timerCallback() override
        {
            const int r = result->load();
            released = buttonDown() ? 0 : released + 1;
            if (! ended && (r >= 0 || released >= 6))
            {
                ended = true;
                active = false;
                if (auto* h = dynamic_cast<FileDrag::Host*> (host.getComponent())) h->fileDragEnded();
            }
            if (r >= 0 || ++ticks > 20 * 300)   // tras 5 minutos ya no importa la respuesta
            {
                stopTimer();
                if (r >= 0 && done) done (r == 1);
                delete this;
            }
        }

        std::shared_ptr<std::atomic<int>> result = std::make_shared<std::atomic<int>> (-1);
        std::function<void (bool)> done;
        juce::Component::SafePointer<juce::Component> host;
        int released = 0, ticks = 0;
        bool ended = false;
    };
}

void FileDrag::start (const juce::File& file, juce::Component* source, std::function<void (bool)> done)
{
    if (active) return;
    active = true;

    // Si quitas el plugin mientras un arrastre sigue esperando, Windows no debe descargar este código.
    static const bool pinned = []
    {
        HMODULE m = nullptr;
        return GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR> (&buttonDown), &m) != 0;
    }();
    juce::ignoreUnused (pinned);

    // después de terminar el evento del mouse
    juce::MessageManager::callAsync ([file, done, safe = juce::Component::SafePointer<juce::Component> (source)]
    {
        if (safe == nullptr || ! buttonDown()) { active = false; if (done) done (true); return; }   // ya lo soltaste: no es un rechazo
        if ((FileDrag::variant & 1) != 0) ReleaseCapture();
        uiThread = GetCurrentThreadId();
        auto* w = new Watcher (safe, done);   // se borra solo
        std::thread ([file, result = w->result] { dragOnThisThread (file, *result); }).detach();
    });
}

#else
void FileDrag::start (const juce::File& file, juce::Component* source, std::function<void (bool)> done)
{
    if (active) return;
    active = true;
    const bool ok = juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, source,
                                                                                [done] { active = false; if (done) done (true); });
    if (! ok) { active = false; if (done) done (false); }
}
#endif
