#pragma once
#include "MelodyGenerator.h"
#include "MidiTranscriber.h"

// Reparte las notas de una canción en las capas del piano roll:
//   melodía  = una nota a la vez, con frases libres (o lo que canta la voz)
//   acordes  = varias notas que empiezan juntas
//   bajo     = el instrumento de bajo o lo más grave
//   arpegio  = notas de una en una, parejas y a saltos
struct SplitOptions
{
    double bpm = 120.0;
    int bars = 8;                 // 1..16
    bool melodyIsApart = false;   // la melodía ya se sacó de la voz: lo demás va a acordes, bajo y arpegio
    bool everythingIsBass = false;
};

class LayerSplitter
{
public:
    static Pattern split (const MidiTranscriber::Result& r, const SplitOptions& opt);   // el segundo 0 = primer compás

    // Dónde empieza de verdad el compás, según las notas. guess = segundo donde se cree que empieza;
    // busca medio compás antes y después, y corrige el tempo si viene un poco desviado.
    struct Grid { double start = 0.0, bpm = 120.0; };
    static Grid findGrid (const MidiTranscriber::Result& r, double bpm, double guess);

    // Un archivo .mid cualquiera (por ejemplo, uno que sueltas encima del plugin).
    static MidiTranscriber::Result readMidiFile (const juce::File& f, double& bpm);
};
