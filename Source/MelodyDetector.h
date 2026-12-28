#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "MelodyGenerator.h"
#include <array>
#include <functional>
#include <vector>

// Convierte audio de una sola voz (tarareo, voz separada, una flauta, una guitarra nota por nota...)
// en notas MIDI. Usa YIN para encontrar la altura de cada pedacito de sonido.
struct PitchFrame
{
    double time = 0.0;   // segundos
    float midi = 0.0f;   // altura (0 = sin nota)
    float level = 0.0f;  // volumen 0..1
};

struct DetectOptions
{
    double bpm = 120.0;
    int quantize = 1;                  // 0 = libre, 1 = 1/16, 2 = 1/8
    bool snapToScale = false;
    std::array<bool, 12> scaleMask {}; // notas permitidas si snapToScale
    int octaveShift = 0;               // -2..+2
    bool startAtFirstNote = true;      // que la primera nota caiga en el tiempo 1
    float sensitivity = 0.5f;          // 0 = solo notas claras, 1 = agarra todo
};

struct DetectedMelody
{
    Pattern pattern;                   // listo para el piano roll
    std::vector<PitchFrame> curve;     // la línea de altura (para dibujarla)
    int keyRoot = 0;                   // tonalidad que parece tener lo que cantaste
    bool keyMinor = false;
    int numNotes = 0;
    double firstNoteSeconds = 0.0;
};

class MelodyDetector
{
public:
    // Paso 1 (lento): la línea de altura del audio (mono, cualquier frecuencia).
    static std::vector<PitchFrame> track (const float* mono, int numSamples, double sampleRate,
                                          std::function<bool()> shouldStop = {});
    // Paso 2 (rápido): de la línea de altura a notas, con las opciones elegidas.
    static std::pair<int, bool> keyOf (const float (&hist)[12]);   // tónica y si es menor, según cuánto suena cada nota
    static DetectedMelody toNotes (const std::vector<PitchFrame>& curve, const DetectOptions& opt);

    // Altura de un pedacito (para mostrar la nota en vivo mientras grabas). 0 si no hay nota.
    static float pitchOf (const float* x, int n, double sampleRate);

    static juce::String noteName (float midi);
};
