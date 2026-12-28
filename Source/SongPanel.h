#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "SongAnalyzer.h"
#include "SongLayers.h"
#include "MidiTranscriber.h"

// Una pista separada (batería, bajo, melodía) que puedes arrastrar a FL Studio.
class StemChip : public juce::Component
{
public:
    StemChip (juce::String n, juce::Colour c) : name (std::move (n)), colour (c) {}
    void setFile (const juce::File& f) { file = f; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; setMouseCursor (juce::MouseCursor::DraggingHandCursor); repaint(); }
    std::function<void (juce::File)> onToMidi;   // botón "Sacar MIDI" (al detector de melodías)
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
private:
    juce::Rectangle<int> midiArea() const { return { getWidth() - 88, getHeight() - 28, 80, 22 }; }
    juce::String name;
    juce::Colour colour;
    juce::File file;
    bool hover = false, dragging = false, overMidi = false;
};

// "MIDI de toda la cancion": clic = sacarlo (o detenerlo); cuando está listo, se arrastra a FL Studio.
class FullMidiChip : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    void setIdle()                          { set ({}, false, 0.0f); }
    void setWorking (float p)               { set ({}, true, p); }
    void setReady (const juce::File& f)     { set (f, false, 1.0f); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    std::function<void()> onClick;          // solo cuando todavía no hay archivo
private:
    void set (const juce::File& f, bool w, float p) { file = f; working = w; progress = p; repaint(); }
    juce::File file;
    bool working = false, hover = false, dragging = false;
    float progress = 0.0f;
};

// Pantalla "Analizar canción": sueltas un WAV/MP3 y te dice tonalidad, escala, BPM y ritmo,
// y te da las pistas separadas.
class SongPanel : public juce::Component,
                  private juce::Timer
{
public:
    explicit SongPanel (EscalaLabProcessor& p);
    ~SongPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

    void startAnalysis (const juce::File& f);
    void chooseFile();
    bool isBusy() const { return job != nullptr && ! stemsMode; }    // analizando tonalidad/BPM
    bool isSeparating() const { return job != nullptr && stemsMode; } // separando pistas
    void startStems();

    std::function<void()> onClose;
    std::function<void (juce::File)> onMelodyFromFile; // "pasar la melodía de la voz al piano roll"
    std::function<void (juce::File, int)> onStemToMidi; // una pista separada al detector de melodías (archivo, octava)
    std::function<void()> onLayersPasted;              // ya se pusieron las capas en el piano roll

private:
    void timerCallback() override;
    void finished (SongAnalysis r);
    void stemsFinished (SongAnalysis r);
    bool analysisDone = false, stemsMode = false;
    juce::File songFile;
    float shownStemProgress = 0.0f;
    void updateVisibility();

    EscalaLabProcessor& proc;
    std::unique_ptr<SongAnalyzerJob> job;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String analyzingName;
    float shownProgress = 0.0f;

    juce::TextButton useAllButton { "Usar todo" }, useKeyButton { "Usar escala" }, useBpmButton { "Usar BPM" },
                     useRhythmButton { "Usar su ritmo" }, anotherButton { "Analizar otra" }, folderButton { "Abrir carpeta" },
                     cancelButton { "Cancelar" }, closeButton { "Cerrar" }, swapButton { "Cambiar" }, altButton,
                     stopStemsButton { "Detener" }, separateButton { "Separar pistas" }, voiceMidiButton { "Melodia de la voz al piano roll" };
    StemChip vocalsChip { "Voz", juce::Colour (0xffa98bff) },
             instChip { "Instrumental (sin voz)", juce::Colour (0xff3cff6a) },
             drumsChip { "Bateria", juce::Colour (0xffff6584) },
             bassChip { "Bajo", juce::Colour (0xffffa451) },
             melodicChip { "Melodia y acordes", juce::Colour (0xff6ee7f0) };
    juce::Label appliedLabel;

    // ---- Canción a capas del piano roll ----
    juce::TextButton layersButton { "Todo en capas al piano roll" };
    juce::ComboBox partBox, lengthBox;
    juce::Label partLabel, layersStatus;
    std::shared_ptr<std::atomic<bool>> layersCancel;
    bool layersWorking = false;
    void refreshPartBox();
    void startLayers (const juce::File& only = {});
    std::shared_ptr<std::atomic<float>> layersProgress;
    void layersFinished (LayerResult r);

    // ---- MIDI de toda la canción (un canal por instrumento) ----
    struct FullMidiJob;
    FullMidiChip fullMidiChip;
    std::unique_ptr<FullMidiJob> fullMidiJob;
    void toggleFullMidi();
    void fullMidiFinished (const MidiTranscriber::Result& r);
};
