#include "MidiClipboard.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
 #include <cstring>

namespace
{
    // nombre registrado con el que los secuenciadores comparten MIDI
    UINT midiFormat() { static const UINT f = RegisterClipboardFormatW (L"Standard MIDI File"); return f; }

    struct OpenedClipboard
    {
        explicit OpenedClipboard (HWND owner)
        {
            // otro programa puede tenerlo ocupado un instante
            for (int i = 0; i < 10 && ! ok; ++i)
            {
                ok = OpenClipboard (owner) != 0;
                if (! ok) Sleep (10);
            }
        }
        ~OpenedClipboard() { if (ok) CloseClipboard(); }
        bool ok = false;
    };

    // El dueño del portapapeles tiene que ser una ventana: con nullptr, SetClipboardData puede fallar tras EmptyClipboard.
    struct OwnerWindow
    {
        HWND h = CreateWindowExW (0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        ~OwnerWindow() { if (h != nullptr) DestroyWindow (h); }
    };
}

bool MidiClipboard::isSupported() { return true; }

bool MidiClipboard::copy (const juce::MemoryBlock& midi)
{
    if (midi.isEmpty() || midiFormat() == 0) return false;
    auto mem = GlobalAlloc (GMEM_MOVEABLE | GMEM_ZEROINIT, midi.getSize());
    if (mem == nullptr) return false;
    if (auto* p = GlobalLock (mem)) { std::memcpy (p, midi.getData(), midi.getSize()); GlobalUnlock (mem); }
    else { GlobalFree (mem); return false; }

    {
        OwnerWindow owner;
        OpenedClipboard cb (owner.h);
        if (! cb.ok) { GlobalFree (mem); return false; }
        EmptyClipboard();
        if (SetClipboardData (midiFormat(), mem) == nullptr) { GlobalFree (mem); return false; }   // si sale bien, la memoria ya es de Windows
    }
    // comprobar que de verdad quedó: solo entonces decimos "Copiado"
    const auto back = read();
    return back.getSize() >= midi.getSize() && std::memcmp (back.getData(), midi.getData(), midi.getSize()) == 0;
}

juce::MemoryBlock MidiClipboard::read()
{
    juce::MemoryBlock out;
    OpenedClipboard cb (nullptr);
    if (! cb.ok) return out;
    if (auto h = GetClipboardData (midiFormat()))
        if (auto* p = GlobalLock (h)) { out.append (p, GlobalSize (h)); GlobalUnlock (h); }
    return out;
}

#else
bool MidiClipboard::isSupported() { return false; }
bool MidiClipboard::copy (const juce::MemoryBlock&) { return false; }
juce::MemoryBlock MidiClipboard::read() { return {}; }
#endif
