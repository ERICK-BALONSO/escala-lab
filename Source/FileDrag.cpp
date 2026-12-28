#include "FileDrag.h"

namespace { bool active = false; }   // solo hilo de la interfaz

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

void FileDrag::start (const juce::File& file, juce::Component* source, std::function<void (bool)> done)
{
    if (active) return;
    active = true;
    // después de terminar el evento del mouse: el arrastre no regresa hasta que sueltas
    juce::MessageManager::callAsync ([file, done, safe = juce::Component::SafePointer<juce::Component> (source)]
    {
        bool dropped = false;
        const bool ole = SUCCEEDED (OleInitialize (nullptr));
        if (safe != nullptr && (GetAsyncKeyState (GetSystemMetrics (SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0)
            if (auto* data = shellObjectFor (file))
            {
                auto* peer = safe->getPeer();
                DWORD effect = DROPEFFECT_NONE;
                ReleaseCapture();
                auto* host = safe->findParentComponentOfClass<Host>();
                const juce::WeakReference<juce::Component> hostAlive (dynamic_cast<juce::Component*> (host));
                if (host != nullptr) host->fileDragStarted();
                const auto r = SHDoDragDrop (peer != nullptr ? (HWND) peer->getNativeHandle() : nullptr, data, nullptr, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
                dropped = r == DRAGDROP_S_DROP && effect != DROPEFFECT_NONE;
                data->Release();
                if (host != nullptr && hostAlive != nullptr) host->fileDragEnded();
            }
        if (ole) OleUninitialize();
        active = false;
        if (done) done (dropped);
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
