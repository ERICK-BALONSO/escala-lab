#pragma once
#include "SongAnalyzer.h"
#include "MelodyGenerator.h"
#include <functional>

// Convierte una canción ya separada en capas para el piano roll:
//  melodía (de la voz), acordes (de la parte de melodía y acordes), bajo (de la pista de bajo)
//  y arreglos (lo que toca el resto de instrumentos, solo con IA).
struct LayerOptions
{
    int startBar = -1;   // -1 = escoger la parte más fuerte (normalmente el coro)
    int bars = 8;        // 4, 8 o 16
};

struct LayerResult
{
    bool ok = false;
    juce::String error;
    Pattern pattern;
    int startBar = 0;
    juce::String summary;   // ej. "Melodia 23 notas, acordes Am - F - C - G, bajo 16 notas"
};

class SongLayers
{
public:
    static LayerResult transcribe (const SongAnalysis& a, const LayerOptions& opt, std::function<bool()> shouldStop = {});
    static int totalBars (const SongAnalysis& a);

    // Acorde (mayor o menor) que mejor encaja con un croma; devuelve raíz (0..11) y si es menor.
    // Prefiere los acordes que están en la escala de la canción.
    static std::pair<int, bool> bestChord (const std::array<float, 12>& chroma, const std::array<bool, 12>& keyMask);
};
