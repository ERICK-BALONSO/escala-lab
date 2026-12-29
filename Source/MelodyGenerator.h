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
    int styleId = 0;
    std::vector<MelodyNote> chords;      // progresión de acordes (opcional)
    juce::String chordNames;             // ej. "Am - F - C - G"
    std::vector<std::array<bool, 12>> barChordTones; // notas del acorde de cada tramo
    std::vector<MelodyNote> bass;        // línea de bajo (capa 3)
    std::vector<MelodyNote> arp;         // arpegio / arreglo (capa 4)

    // Capas: 0 = melodía, 1 = acordes, 2 = bajo, 3 = arpegio / arreglos
    static constexpr int numLayers = 4;
    std::vector<MelodyNote>& layer (int i)             { return i == 0 ? notes : (i == 1 ? chords : (i == 2 ? bass : arp)); }
    const std::vector<MelodyNote>& layer (int i) const { return i == 0 ? notes : (i == 1 ? chords : (i == 2 ? bass : arp)); }
    static const char* layerName (int i)               { static const char* n[] = { "Melodia", "Acordes", "Bajo", "Arpegio" }; return n[juce::jlimit (0, 3, i)]; }
    bool hasExtraLayers() const                        { return ! chords.empty() || ! bass.empty() || ! arp.empty(); }
};

// Estilos de melodía. Cada uno tiene sus propios ritmos, largo de notas y forma de moverse.
namespace Styles
{
    enum Id { Libre = 0, Pop, Trap, Reggaeton, RnB, Arpegio, Balada, Regional, Electronica, Dancehall, Afrobeat,
              Dembow, HipHop, FunkBR, Caribe, numStyles };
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
    bool withChords = false;            // generar también acordes
};

class MelodyGenerator
{
public:
    // Crea una melodía nueva. avoid = melodías que ya salieron: busca una que no se les parezca.
    static Pattern generate (const GeneratorSettings& s, juce::int64 seed, const std::vector<const std::vector<MelodyNote>*>& avoid = {});

    // Parte de una melodía que ya existe: la varía, le cambia el ritmo o le cambia las notas (siempre en la escala).
    // Los acordes, el bajo y el arpegio se quedan igual. amount: 0 = casi igual, 1 = muy distinta (solo para Variar).
    enum class Remix { Variar, Ritmo, Notas };
    static Pattern remix (const Pattern& source, const GeneratorSettings& s, Remix what, float amount, juce::int64 seed,
                          const std::vector<const std::vector<MelodyNote>*>& avoid = {});

    // 0 = nada que ver, 1 = la misma melodía (aunque empiece en otra nota).
    static float similarity (const std::vector<MelodyNote>& a, const std::vector<MelodyNote>& b);

    // Convierte el patrón en un archivo MIDI (960 ticks por negra).
    // what: 0 = todo, 1 = solo melodía, 2 = solo acordes, 3 = solo bajo, 4 = solo arpegio
    static bool writeMidiFile (const Pattern& p, double bpm, const juce::File& file, int what = 0);

    // Lo mismo, pero todo en una sola pista y en memoria: para copiar y pegar en el piano roll de FL.
    static juce::MemoryBlock midiForClipboard (const Pattern& p, double bpm, int what = 0);

    // Swing (0..1) y humanizar (0..1): devuelve una copia con tiempos/fuerza ajustados.
    static Pattern applyFeel (const Pattern& p, float swing, float humanize);

    static void addChords (Pattern& p, const GeneratorSettings& s, juce::Random& r, const std::vector<int>& progression = {});
};
