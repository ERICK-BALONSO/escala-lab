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
// Y la separa en pistas: con IA (voz, batería, bajo, otros) o, si no está la IA, versión básica.
struct SongAnalysis
{
    bool ok = false;
    juce::String error;
    juce::String songName;
    juce::File source;                 // el archivo original
    double lengthSeconds = 0.0;

    int root = 0;              // 0 = Do ... 11 = Si
    bool minor = false;
    float keyConfidence = 0.0f; // 0..1
    int altRoot = 0;           // segunda opción
    bool altMinor = false;
    std::array<float, 12> chroma {};

    double bpm = 120.0;
    double firstBeatSeconds = 0.0;   // dónde cae el primer "tiempo 1"
    std::array<bool, 16> rhythm {};

    juce::File drums, bass, melodic;   // pistas separadas
    juce::File vocals, instrumental;   // solo con IA
    bool aiStems = false;              // ¿se separó con IA?
    bool stemsReady = false;
    juce::String stemsError;
};

class SongAnalyzer
{
public:
    // Hace todo el trabajo (tarda unos segundos). progress va de 0 a 1.
    // shouldStop permite cancelar.
    static SongAnalysis analyze (const juce::File& file, std::atomic<float>& progress,
                                 std::function<bool()> shouldStop, bool separate = true);

    // Separa las pistas (con IA si está instalada). Llena drums/bass/melodic/vocals/instrumental.
    static bool separateStems (const juce::File& file, SongAnalysis& res, std::atomic<float>& progress,
                               std::function<bool()> shouldStop, bool allowAi = true);
    static juce::File stemsFolder();

    static juce::String keyName (int root, bool minor);
};

// Corre el análisis en segundo plano para no congelar FL Studio.
// Primero da tonalidad/BPM/ritmo (rápido) y después las pistas separadas (la IA tarda más).
class SongAnalyzerJob : public juce::Thread
{
public:
    // Analiza (tonalidad, BPM, ritmo). Las pistas se separan solo si lo pides (startStems).
    SongAnalyzerJob (juce::File f, std::function<void (SongAnalysis)> done, std::function<void (SongAnalysis)> stemsDone)
        : juce::Thread ("MonoBoy analisis"), file (std::move (f)), onDone (std::move (done)), onStems (std::move (stemsDone)) {}
    ~SongAnalyzerJob() override { stopThread (30000); }

    // Para separar pistas de una canción ya analizada
    void setStemsOnly (const SongAnalysis& base) { stemsOnly = true; result = base; }

    void run() override
    {
        auto stop = [this] { return threadShouldExit(); };
        if (! stemsOnly)
        {
            result = SongAnalyzer::analyze (file, progress, stop, false);
            if (threadShouldExit()) return;
            post (onDone, result);
            return;
        }
        separating = true;
        SongAnalyzer::separateStems (file, result, stemProgress, stop);
        separating = false;
        if (threadShouldExit()) return;
        post (onStems, result);
    }

    std::atomic<float> progress { 0.0f }, stemProgress { 0.0f };
    std::atomic<bool> separating { false };

private:
    void post (const std::function<void (SongAnalysis)>& cb, const SongAnalysis& r)
    {
        auto c = cb;
        juce::MessageManager::callAsync ([c, r] { if (c) c (r); });
    }
    juce::File file;
    std::function<void (SongAnalysis)> onDone, onStems;
    bool stemsOnly = false;
    SongAnalysis result;
};
