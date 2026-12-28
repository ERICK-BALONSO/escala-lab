#pragma once
#include <juce_core/juce_core.h>

// El "portapapeles MIDI" de Windows: lo que copias aquí se pega en el piano roll de FL Studio
// con Ctrl + Shift + V (Paste from MIDI clipboard), sin arrastrar archivos.
class MidiClipboard
{
public:
    static bool isSupported();                               // solo Windows
    static bool copy (const juce::MemoryBlock& midiFile);    // bytes de un .mid
    static juce::MemoryBlock read();                         // lo que haya copiado (vacío si no hay MIDI)
};
