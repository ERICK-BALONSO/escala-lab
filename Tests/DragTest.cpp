// Prueba de arrastre en Windows con el mouse de verdad (SendInput):
//   DragTest destino <archivo>          ventana que recibe archivos y anota lo que le sueltan
//   DragTest copiar <segundos>          copia un MIDI y se queda abierto ese tiempo (0 = se cierra de inmediato)
//   DragTest leer                       lo lee desde otro programa, como haría FL
//   DragTest origen <juce|nuevo|app|incrustado> <archivo>   arrastra desde nuestra ventana hasta esa
#include "../Source/PluginEditor.h"
#include "../Source/FileDrag.h"
#include "../Source/MidiClipboard.h"
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <iostream>
#include <thread>

struct Target : juce::Component, juce::FileDragAndDropTarget
{
    explicit Target (juce::File f) : log (std::move (f)) { setSize (300, 400); }
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& f, int, int) override { log.replaceWithText (f.joinIntoString ("|")); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::blue); }
    juce::File log;
};

struct Source : juce::Component
{
    explicit Source (bool j) : useJuce (j) { setSize (300, 200); file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arrastre.mid"); file.replaceWithText ("x"); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::green); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (started || e.getDistanceFromDragStart() < 6) return;
        started = true;
        std::cout << "  empieza el arrastre\n";
        if (useJuce) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this, [] { std::cout << "  JUCE termino\n"; });
        else FileDrag::start (file, this, [this] (bool ok) { finished = true; std::cout << "  termino, aceptado=" << ok << "\n"; });
    }
    void mouseDown (const juce::MouseEvent&) override { ++clicks; }
    bool useJuce, started = false, finished = false;
    int clicks = 0;
    juce::File file;
};

// Como FL: ventana en el mismo hilo que el plugin, que al recibir el archivo abre su propio diálogo antes de responder.
struct FakeFL : IDropTarget
{
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** o) override
    {
        if (id == IID_IUnknown || id == IID_IDropTarget) { *o = this; return S_OK; }
        *o = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE DragEnter (IDataObject*, DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; return S_OK; }
    HRESULT STDMETHODCALLTYPE DragOver (DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; return S_OK; }
    HRESULT STDMETHODCALLTYPE DragLeave() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Drop (IDataObject* d, DWORD, POINTL, DWORD* e) override
    {
        FORMATETC f { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM m {};
        if (SUCCEEDED (d->GetData (&f, &m)))
        {
            wchar_t name[1024] {};
            DragQueryFileW ((HDROP) m.hGlobal, 0, name, 1024);
            got = juce::String (name);
            ReleaseStgMedium (&m);
        }
        std::thread ([ms = wait] { Sleep (ms); if (auto w = FindWindowW (nullptr, L"Import MIDI")) PostMessageW (w, WM_CLOSE, 0, 0); }).detach();
        MessageBoxW (nullptr, L"Import MIDI", L"Import MIDI", MB_OK);
        ++drops;
        *e = DROPEFFECT_COPY;
        return S_OK;
    }
    juce::String got;
    int drops = 0;
    DWORD wait = 1200;
};

static void mouse (DWORD flags, int x, int y)
{
    INPUT i {};
    i.type = INPUT_MOUSE;
    i.mi.dx = (LONG) (x * 65535.0 / (GetSystemMetrics (SM_CXSCREEN) - 1));
    i.mi.dy = (LONG) (y * 65535.0 / (GetSystemMetrics (SM_CYSCREEN) - 1));
    i.mi.dwFlags = flags | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;
    if (SendInput (1, &i, sizeof (i)) != 1) std::cout << "  SendInput fallo " << GetLastError() << "\n";
    Sleep (40);
}

int main (int argc, char** argv)
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String mode = argc > 1 ? argv[1] : "", kind = argc > 2 ? argv[2] : "";
    auto* mm = juce::MessageManager::getInstance();

    if (mode == "copiar" || mode == "leer")
    {
        Pattern p; p.lengthSteps = 16; p.notes = { { 60, 0, 4, 100 }, { 64, 4, 4, 100 } };
        const auto midi = MelodyGenerator::midiForClipboard (p, 100.0);
        if (mode == "copiar")
        {
            const bool ok = MidiClipboard::copy (midi);
            std::cout << "copiar: " << ok << "\n";
            Sleep ((DWORD) kind.getIntValue() * 1000);
            return ok ? 0 : 1;
        }
        const auto got = MidiClipboard::read();
        const bool same = got.getSize() >= midi.getSize() && std::memcmp (got.getData(), midi.getData(), midi.getSize()) == 0;
        std::cout << (same ? "OK   " : "FALLA ") << "pegar desde otro programa (" << got.getSize() << " bytes)\n";
        return same ? 0 : 1;
    }

    if (mode == "destino")
    {
        Target t { juce::File (argv[2]) };
        t.addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
        t.setTopLeftPosition (GetSystemMetrics (SM_CXSCREEN) - 310, 20);
        t.setAlwaysOnTop (true);
        t.setVisible (true);
        juce::Timer::callAfterDelay (40000, [mm] { mm->stopDispatchLoop(); });
        mm->runDispatchLoop();
        return 0;
    }

    if (mode == "destino-lento")   // otro programa que tarda en responder, como FL con su ventana de importar abierta
    {
        OleInitialize (nullptr);
        WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"Lento"; wc.hInstance = GetModuleHandleW (nullptr);
        RegisterClassW (&wc);
        auto w = CreateWindowExW (WS_EX_TOPMOST, L"Lento", L"Lento", WS_POPUP | WS_VISIBLE, GetSystemMetrics (SM_CXSCREEN) - 310, 20, 300, 400, nullptr, nullptr, wc.hInstance, nullptr);
        FakeFL target;
        target.wait = 6000;
        RegisterDragDrop (w, &target);
        juce::Timer::callAfterDelay (30000, [mm] { mm->stopDispatchLoop(); });
        mm->runDispatchLoop();
        ExitProcess (0);
    }

    if (mode == "vivo")   // ¿nuestra ventana sigue viva mientras el otro programa no responde?
    {
        auto src = std::make_unique<Source> (false);
        src->addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
        src->setTopLeftPosition (0, 0);
        src->setVisible (true);
        src->toFront (true);
        int beats = 0, during = 0;
        struct Beat : juce::Timer { std::function<void()> f; void timerCallback() override { f(); } } beat;
        beat.f = [&] { ++beats; };
        beat.startTimer (50);
        std::thread driver ([&]
        {
            Sleep (1500);
            const int tx = GetSystemMetrics (SM_CXSCREEN) - 160, ty = 220;
            mouse (0, 150, 100); mouse (MOUSEEVENTF_LEFTDOWN, 150, 100);
            for (int i = 1; i <= 25; ++i) mouse (0, 150 + (tx - 150) * i / 25, 100 + (ty - 100) * i / 25);
            Sleep (300);
            mouse (MOUSEEVENTF_LEFTUP, tx, ty);
            Sleep (1000);
            const int before = beats;
            mouse (0, 120, 80); mouse (MOUSEEVENTF_LEFTDOWN, 120, 80); mouse (MOUSEEVENTF_LEFTUP, 120, 80);
            Sleep (2000);
            during = beats - before;
            juce::MessageManager::callAsync ([mm] { mm->stopDispatchLoop(); });
        });
        mm->runDispatchLoop();
        driver.join();
        const bool ok = src->started && during > 15 && src->clicks == 2 && ! src->finished /* el otro sigue ocupado */ && ! FileDrag::isActive();
        std::cout << (ok ? "OK   " : "FALLA ") << "la ventana sigue viva mientras el otro programa no responde: " << during << " latidos en 2 s, " << src->clicks << " clics\n";
        std::cout.flush();
        ExitProcess (ok ? 0 : 1);
    }

    if (mode == "fl")
    {
        OleInitialize (nullptr);
        EscalaLabProcessor proc;
        proc.setPlayConfigDetails (0, 2, 44100, 512);
        proc.prepareToPlay (44100, 512);
        const int sw = GetSystemMetrics (SM_CXSCREEN), sh = GetSystemMetrics (SM_CYSCREEN);
        WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"FLFalso"; wc.hInstance = GetModuleHandleW (nullptr);
        RegisterClassW (&wc);
        auto main = CreateWindowExW (0, L"FLFalso", L"FL", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, sw, sh, nullptr, nullptr, wc.hInstance, nullptr);
        FakeFL target;
        const bool registered = SUCCEEDED (RegisterDragDrop (main, &target));
        std::unique_ptr<juce::Component> ed (proc.createEditor());
        const auto full = ed->getLocalBounds();
        ed->addToDesktop (0, main);
        ed->setTopLeftPosition (0, 0);
        ed->setVisible (true);
        const juce::Point<int> from { ed->getWidth() / 2 - 120, ed->getHeight() - 42 };
        std::cout << "fl: pantalla " << sw << "x" << sh << ", el plugin mide " << full.toString() << " y tapa todo\n";
        int beats = 0, beatsAtEnd = 0;   // para saber si la ventana sigue viva
        struct Beat : juce::Timer { std::function<void()> f; void timerCallback() override { f(); } } beat;
        beat.f = [&] { ++beats; };
        beat.startTimer (50);
        std::thread driver ([&]
        {
            Sleep (5000);
            for (int turn = 0; turn < 2; ++turn)   // la segunda vez es la que fallaba en otros plugins
            {
                POINT p { from.x, juce::jmin (from.y, sh - 5) };
                mouse (0, p.x, p.y); mouse (MOUSEEVENTF_LEFTDOWN, p.x, p.y);
                const int tx = sw - 150, ty = 300;
                for (int i = 1; i <= 25; ++i) mouse (0, p.x + (tx - p.x) * i / 25, p.y + (ty - p.y) * i / 25);
                Sleep (300);
                mouse (MOUSEEVENTF_LEFTUP, tx, ty);
                Sleep (3000);
            }
            const int before = beats;
            Sleep (1000);
            beatsAtEnd = beats - before;
            juce::MessageManager::callAsync ([mm] { mm->stopDispatchLoop(); });
        });
        mm->runDispatchLoop();
        driver.join();
        const bool ok = registered && target.drops == 2 && target.got.endsWith (".mid") && beatsAtEnd > 5 && ed->getLocalBounds() == full;
        std::cout << (ok ? "OK   " : "FALLA ") << "arrastre dentro de un FL tapado: soltados " << target.drops << ", " << target.got
                  << ", reloj " << beatsAtEnd << ", tamano final " << ed->getLocalBounds().toString() << "\n";
        RevokeDragDrop (main);
        std::cout.flush();
        ExitProcess (ok ? 0 : 1);
    }

    const juce::File log { juce::String (argv[3]) };
    log.deleteFile();
    std::unique_ptr<EscalaLabProcessor> proc;
    std::unique_ptr<juce::Component> comp;
    HWND host = nullptr;
    juce::Point<int> inside { 150, 100 };
    if (kind == "app" || kind == "incrustado")
    {
        proc = std::make_unique<EscalaLabProcessor>();
        proc->setPlayConfigDetails (0, 2, 44100, 512);
        proc->prepareToPlay (44100, 512);
        comp.reset (proc->createEditor());
        inside = { comp->getWidth() / 2 - 120, comp->getHeight() - 42 };   // botón "Arrastra a FL Studio"
    }
    else comp = std::make_unique<Source> (kind == "juce");

    if (kind == "incrustado")   // como dentro de un DAW: hijo de una ventana ajena
    {
        WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"HostFalso"; wc.hInstance = GetModuleHandleW (nullptr);
        RegisterClassW (&wc);
        host = CreateWindowExW (0, L"HostFalso", L"Host", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, comp->getWidth(), comp->getHeight(), nullptr, nullptr, wc.hInstance, nullptr);
        comp->addToDesktop (0, host);
        comp->setTopLeftPosition (0, 0);
    }
    else
    {
        comp->addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
        comp->setTopLeftPosition (0, 0);
    }
    comp->setVisible (true);
    comp->toFront (true);
    std::cout << kind << ": pantalla " << GetSystemMetrics (SM_CXSCREEN) << "x" << GetSystemMetrics (SM_CYSCREEN) << ", ventana " << comp->getWidth() << "x" << comp->getHeight() << "\n";

    // El destino siempre queda encima, a la derecha.
    const int tx = GetSystemMetrics (SM_CXSCREEN) - 160, ty = 220;
    std::thread driver ([&, inside]
    {
        Sleep (5000);   // la pantalla de inicio se va sola
        POINT p { inside.x, inside.y };
        ClientToScreen ((HWND) comp->getPeer()->getNativeHandle(), &p);
        const int y0 = juce::jmin ((int) p.y, GetSystemMetrics (SM_CYSCREEN) - 5);
        mouse (0, p.x, y0); mouse (0, p.x + 1, y0);
        mouse (MOUSEEVENTF_LEFTDOWN, p.x, y0);
        for (int i = 1; i <= 30; ++i) mouse (0, p.x + (tx - p.x) * i / 30, y0 + (ty - y0) * i / 30);
        Sleep (500);
        mouse (0, tx + 2, ty);
        mouse (MOUSEEVENTF_LEFTUP, tx, ty);
        Sleep (2500);
        juce::MessageManager::callAsync ([mm] { mm->stopDispatchLoop(); });
    });
    mm->runDispatchLoop();
    driver.join();
    const auto got = log.loadFileAsString();
    std::cout << (got.isNotEmpty() ? "OK   " : "FALLA ") << "arrastre " << kind << ": " << got << "\n";
    comp.reset();
    if (host != nullptr) DestroyWindow (host);
    std::cout.flush();
    ExitProcess (got.isNotEmpty() ? 0 : 1);
}
