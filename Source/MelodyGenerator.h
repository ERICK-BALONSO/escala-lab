#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

// Una nota de la melodía. Las posiciones están en "pasos" de 1/16 (4 pasos = 1 tiempo).
struct MelodyNote
{
    int pitch = 60;        // nota MIDI (60 = Do central)
    double start = 0.0;    // en pasos de 1/16
    double length = 1.0;   // en pasos de 1/16
    int velocity = 100;
};

struct Pattern
{
    std::vector<MelodyNote> notes;
    int lengthSteps = 64;  // 16 pasos por compás
    juce::String description; // ej. "Trap - forma AABA - sube y baja"
};

// Estilos de melodía. Cada uno tiene sus propios ritmos, largo de notas y forma de moverse.
namespace Styles
{
    enum Id { Libre = 0, Pop, Trap, Reggaeton, RnB, Arpegio, Balada, Regional, Electronica, Dancehall, Afrobeat, numStyles };
    juce::StringArray names();   // incluye "Sorpresa (mezcla)" al final
    constexpr int sorpresa = numStyles;
}

struct GeneratorSettings
{
    int root = 0;                       // 0 = Do ... 11 = Si
    std::array<bool, 12> allowed {};    // notas permitidas (unión de escalas)
    int baseOctave = 4;                 // octava donde empieza la melodía
    int bars = 4;                       // compases
    float density = 0.5f;               // 0 = pocas notas, 1 = muchas
    float jumps = 0.3f;                 // 0 = notas juntitas, 1 = saltos grandes
    int style = Styles::Libre;
    bool useRhythm = false;             // usar el ritmo de ejemplo del usuario
    std::array<bool, 16> rhythm {};     // ritmo de ejemplo (1 compás, 16 pasos)
    float rhythmFreedom = 0.15f;        // cuánto puede cambiar el ritmo entre variaciones
};

class MelodyGenerator
{
public:
    static Pattern generate (const GeneratorSettings& s, juce::int64 seed);

    // Convierte el patrón en un archivo MIDI (960 ticks por negra).
    static bool writeMidiFile (const Pattern& p, double bpm, const juce::File& file);
};
