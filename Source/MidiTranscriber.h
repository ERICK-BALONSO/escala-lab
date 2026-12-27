#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

// Saca el MIDI de una canción completa: todas las notas, separadas por instrumento, más la batería.
// El trabajo pesado lo hace un programa aparte (monoboy_midi) que viene en el paquete de IA:
// así el plugin sigue ligero y, si el programa falla, FL Studio no se cierra.
//
// El programa se llama así:   monoboy_midi MODELO AUDIO FRECUENCIA SALIDA
//   AUDIO  = muestras float de 32 bits, mono, sin encabezado.
//   SALIDA = texto, aparece completo al terminar. Mientras, SALIDA.progreso tiene un número de 0 a 1.
//     T programa esBateria nombre          (una línea por instrumento, en orden)
//     N instrumento inicio fin nota fuerza  (segundos)
//     OK   |   ERROR mensaje               (última línea)
class MidiTranscriber
{
public:
    struct Track { juce::String name; int program = 0; bool isDrum = false; };
    struct Note  { int track = 0; double start = 0.0, end = 0.0; int pitch = 60, velocity = 100; };
    struct Result
    {
        bool ok = false;
        juce::String error;
        std::vector<Track> tracks;
        std::vector<Note> notes;
    };

    static juce::File findFolder();      // carpeta con el programa y su modelo ({} si no está)
    static bool isAvailable();

    struct Range { double start = 0.0, length = 0.0; bool drums = true; };   // length 0 = hasta el final

    // Tarda minutos en canciones largas: llamar desde otro hilo. Los tiempos salen contados desde range.start.
    static Result transcribe (const juce::File& song, std::function<void (float)> progress, std::function<bool()> shouldStop, Range range);
    static Result transcribe (const juce::File& song, std::function<void (float)> progress, std::function<bool()> shouldStop)
    {
        return transcribe (song, std::move (progress), std::move (shouldStop), Range());
    }

    // Lee el texto que escribe el programa.
    static Result parse (const juce::String& text);

    // Una pista MIDI por instrumento. El primer tiempo 1 de la canción cae justo al inicio de un compás.
    static bool writeMidiFile (const Result& r, double bpm, double firstBeatSeconds, const juce::File& file);
};
