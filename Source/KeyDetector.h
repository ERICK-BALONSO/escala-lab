#pragma once
#include <array>
#include <functional>
#include <vector>

// Detecta la tonalidad (nota base + mayor o menor) de un audio.
// Mira qué notas suenan en graves, medios y agudos y las compara con un modelo pequeño (72 números)
// ajustado con 508 canciones reales de hip hop, reggae, pop, disco, rock y electrónica.
class KeyDetector
{
public:
    static constexpr double rate = 22050.0;   // el audio debe venir a esta frecuencia, en mono

    struct Result
    {
        int root = 0, altRoot = 0;            // 0 = Do ... 11 = Si
        bool minor = false, altMinor = false; // alt = la mejor opción que usa otras notas
        float confidence = 0.0f;              // probabilidad de que las notas de la escala sean las correctas (0..1)
        std::array<float, 12> chroma {};      // cuánto suena cada nota (0..1)
    };
    static Result detect (const std::vector<float>& mono, const std::function<void (float)>& progress, const std::function<bool()>& shouldStop);
};
