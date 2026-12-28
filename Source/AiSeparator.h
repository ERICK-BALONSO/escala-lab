#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <array>
#include <functional>

// Separación con IA (HTDemucs de Meta, licencia MIT) usando ONNX Runtime.
// Separa en: batería, bajo, otros (melodía/acordes) y voz.
// El modelo y la librería se instalan en la carpeta "IA" (ver findFolder()).
class AiSeparator
{
public:
    enum Source { drums = 0, bass, other, vocals, numSources };
    static constexpr double modelRate = 44100.0;

    // ¿Está instalada la IA? (busca la carpeta con el modelo y la librería)
    static bool isAvailable();
    static juce::File findFolder();
    static juce::Array<juce::File> candidateFolders();   // lugares donde puede estar la carpeta "IA"

    // audio: 1 o 2 canales a cualquier frecuencia. Devuelve las 4 pistas en estéreo a 44.1 kHz.
    // progress(0..1) se llama de vez en cuando; si shouldStop() devuelve true, se cancela.
    struct Result
    {
        bool ok = false;
        juce::String error;
        std::array<juce::AudioBuffer<float>, numSources> stems;
    };
    static Result separate (const juce::AudioBuffer<float>& audio, double sampleRate,
                            std::function<void (float)> progress, std::function<bool()> shouldStop);

    // Convierte un buffer a otra frecuencia (sinc de alta calidad).
    static juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate);
};
