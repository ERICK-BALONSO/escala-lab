#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "MelodyGenerator.h"
#include "Scales.h"
#include "SongAnalyzer.h"
#include "Sounds.h"
#include <atomic>

class EscalaLabProcessor : public juce::AudioProcessor,
                           private juce::AudioProcessorValueTreeState::Listener,
                           private juce::AsyncUpdater
{
public:
    static constexpr int numVariations = 8;
    static constexpr int lowestNote = 36;   // C2
    static constexpr int highestNote = 96;  // C7

    EscalaLabProcessor();
    ~EscalaLabProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MonoBoy-Lab"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- Lo que usa la interfaz ----
    juce::AudioProcessorValueTreeState params;

    int getRoot() const;
    int getScale1() const;
    int getScale2() const;   // -1 = ninguna
    std::array<bool, 12> getScaleMask1() const;
    std::array<bool, 12> getScaleMask2() const;
    std::array<bool, 12> getCombinedMask() const;

    void generateVariations();               // crea 8 melodías nuevas
    void remixSelected (MelodyGenerator::Remix what);  // 7 melodías a partir de la elegida (la original queda en el 1)
    bool canGoBack() const    { return historyPos > 0; }
    bool canGoForward() const { return historyPos + 1 < (int) history.size(); }
    void goBack()    { if (canGoBack())    openBatch (historyPos - 1); }   // regresa a las 8 melodías de antes
    void goForward() { if (canGoForward()) openBatch (historyPos + 1); }
    void selectVariation (int i);
    int getSelectedVariation() const { return selected.load(); }

    Pattern getPattern() const;              // copia de la melodía elegida
    void setPattern (const Pattern& p);      // edición manual desde el piano roll
    void clearPattern();

    std::array<bool, 16> getRhythm() const;
    void setRhythm (const std::array<bool, 16>& r);

    void setPreviewing (bool shouldPlay);
    bool isPreviewing() const { return previewing.load(); }
    double getPlayheadSteps() const { return playheadSteps.load(); } // -1 si no suena
    double getHostBpm() const { return hostBpm.load(); }
    double getEffectiveBpm() const;          // el BPM que usa el plugin ahora mismo
    void togglePreview() { setPreviewing (! isPreviewing()); }
    void stopPreview();                      // detiene y regresa al inicio
    // Barra de inicio a fin: repetir solo una parte al escuchar (en pasos de 1/16)
    void setLoop (double start, double end)  { loopStart = start; loopEnd = end; cue = -1.0; }
    void clearLoop()                         { setLoop (0.0, 0.0); }
    bool getLoop (int lengthSteps, double& start, double& end) const;   // false = se repite toda (start y end = toda)
    // De dónde empieza Play: donde diste clic en la línea de tiempo, o el inicio de la parte marcada
    void setCue (double step)                { cue = step; resetPreview = true; }
    double getStartStep (int lengthSteps) const;
    void setAudition (const Pattern* p);     // escuchar otras notas sin tocar la melodía (nullptr = volver a la melodía)

    juce::File exportMidiToTempFile (int what = 0, bool singleTrack = false); // para arrastrar a FL Studio (0 todo, 1 melodía, 2 acordes, 3 bajo, 4 arpegio)

    // ---- Capas (escuchar juntas o separadas) ----
    static juce::String layerParamId (int layer) { return "layer" + juce::String (layer); }
    bool isLayerOn (int layer) const;
    void setLayerOn (int layer, bool on);

    // ---- Me gusta / no me gusta ----
    void rateVariation (int i, int rating);  // 1 = me gusta, -1 = no me gusta, 0 = nada
    int getRating (int i) const { return ratings[(size_t) juce::jlimit (0, numVariations - 1, i)]; }
    int getNumLikes() const { return (int) likedStyles.size(); }

    // ---- Presets ----
    juce::StringArray getPresetNames() const;
    void loadPreset (const juce::String& name);
    void savePreset (const juce::String& name);
    juce::File getPresetFolder() const;
    juce::String currentPreset;
    bool splashShown = false;

    // Patrón listo para sonar/exportar (con swing, humanizar y acordes si están activos)
    Pattern getPlaybackPattern() const;

    std::atomic<int> patternVersion { 0 };   // cambia cuando la melodía cambia
    juce::MidiKeyboardState keyboardState;   // notas que se tocan desde la interfaz

    // ---- Lector de canciones ----
    SongAnalysis lastAnalysis;               // último análisis (solo hilo de la interfaz)
    void setParamValue (const juce::String& id, float realValue);
    void applySongKey (const SongAnalysis& a);     // pone tónica + escala
    void applySongBpm (const SongAnalysis& a);     // pone el BPM
    void applySongRhythm (const SongAnalysis& a);  // copia su ritmo al pad

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void renderRange (double fromSteps, double toSteps, int startSample, double samplesPerStep,
                      const Pattern& p, juce::MidiBuffer& out, double loopFrom, double loopTo);
    void stopOrphanNotes (const Pattern& p, double pos, juce::MidiBuffer& out);
    void allNotesOff (juce::MidiBuffer& out, int sample);
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { refreshPlayback(); }
    void refreshPlayback();
    std::unique_ptr<Pattern> audition;        // solo hilo de la interfaz
    Pattern playPattern;                      // lo que suena (protegido por lock)
    std::atomic<int> playPatternStyle { 0 }, playVersion { 1 };
    Pattern audioPattern;                     // copia que usa el hilo de audio
    int audioPatternVersion = 0;
    juce::MidiBuffer generated;
    std::array<int, 8> ratings {};
    // Historial: cada vez que generas se guardan las 8 de antes, para poder regresar (solo hilo de la interfaz)
    struct Batch { std::array<Pattern, 8> patterns; std::array<int, 8> ratings {}; int selected = 0; };
    std::vector<Batch> history;
    int historyPos = -1;
    static constexpr int maxHistory = 40;
    GeneratorSettings getGeneratorSettings() const;
    void saveCurrentBatch();
    void showBatch (const Batch&);
    void addBatch (Batch);
    void openBatch (int index);
    std::vector<int> likedStyles, dislikedStyles;
    std::vector<std::array<bool, 16>> likedRhythms;

    mutable juce::SpinLock lock;
    std::array<Pattern, numVariations> variations;
    std::array<bool, 16> rhythm { true, false, false, true, false, false, true, false,
                                  false, false, true, false, true, false, false, false };
    std::atomic<int> selected { 0 };
    juce::int64 nextSeed = juce::Time::currentTimeMillis();

    std::atomic<int> soundPreset { 0 }, bassSound { Sounds::Bajo808 };
    juce::Synthesiser synth;
    std::atomic<bool> previewing { false };
    bool wasPlaying = false;
    double previewPosSteps = 0.0;
    std::atomic<double> loopStart { 0.0 }, loopEnd { 0.0 }, cue { -1.0 };   // fin <= inicio = toda la melodía
    std::atomic<bool> auditioning { false };
    std::atomic<double> playheadSteps { -1.0 };
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> hostHasBpm { false };
    std::atomic<bool> resetPreview { true };
    std::array<std::array<bool, 128>, Pattern::numLayers> activeNotes {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EscalaLabProcessor)
};
