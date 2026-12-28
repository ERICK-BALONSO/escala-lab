// Prueba de arrastre en Windows con el mouse de verdad (SendInput):
//   DragTest destino <archivo>          ventana que recibe archivos y anota lo que le sueltan
//   DragTest copiar <segundos>          copia un MIDI y se queda abierto ese tiempo (0 = se cierra de inmediato)
//   DragTest leer                       lo lee desde otro programa, como haría FL
//   DragTest origen <juce|nuevo|app|incrustado> <archivo>   arrastra desde nuestra ventana hasta esa
#include "../Source/PluginEditor.h"
#include "../Source/FileDrag.h"
#include "../Source/MidiClipboard.h"
#include <windows.h>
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
        else FileDrag::start (file, this, [] (bool ok) { std::cout << "  termino, aceptado=" << ok << "\n"; });
    }
    bool useJuce, started = false;
    juce::File file;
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
