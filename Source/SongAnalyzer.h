#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <array>
#include <atomic>
#include <functional>

// Lee una canción (WAV, MP3, FLAC, AIFF, OGG) y detecta:
//  - tonalidad y escala (mayor / menor)
//  - BPM
//  - el ritmo principal (16 pasos)
// Y la separa (versión básica, sin IA) en: batería, bajo y melodía + acordes.
struct SongAnalysis
{
    bool ok = false;
    juce::String error;
    juce::String songName;
    double lengthSeconds = 0.0;

    int root = 0;              // 0 = Do ... 11 = Si
    bool minor = false;
    float keyConfidence = 0.0f; // 0..1
    int altRoot = 0;           // segunda opción
    bool altMinor = false;
    std::array<float, 12> chroma {};

    double bpm = 120.0;
    std::array<bool, 16> rhythm {};

    juce::File drums, bass, melodic;
};

class SongAnalyzer
{
public:
    // Hace todo el trabajo (tarda unos segundos). progress va de 0 a 1.
    // shouldStop permite cancelar.
    static SongAnalysis analyze (const juce::File& file, std::atomic<float>& progress,
                                 std::function<bool()> shouldStop, bool separate = true);

    static juce::String keyName (int root, bool minor);
};

// Corre el análisis en segundo plano para no congelar FL Studio.
class SongAnalyzerJob : public juce::Thread
{
public:
    SongAnalyzerJob (juce::File f, std::function<void (SongAnalysis)> done)
        : juce::Thread ("EscalaLab analisis"), file (std::move (f)), onDone (std::move (done)) {}
    ~SongAnalyzerJob() override { stopThread (10000); }

    void run() override
    {
        auto result = SongAnalyzer::analyze (file, progress, [this] { return threadShouldExit(); });
        if (threadShouldExit()) return;
        auto cb = onDone;
        juce::MessageManager::callAsync ([cb, result] { if (cb) cb (result); });
    }

    std::atomic<float> progress { 0.0f };

private:
    juce::File file;
    std::function<void (SongAnalysis)> onDone;
};
