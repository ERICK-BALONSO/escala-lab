#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PianoRoll.h"
#include "Theme.h"
#include "SongPanel.h"
#include "VoicePanel.h"
#include "LayerSplitter.h"
#include "MidiClipboard.h"
#include "FileDrag.h"
#include "FlScript.h"

// Pad de 16 pasos donde marcas el ritmo de ejemplo.
class RhythmPad : public juce::Component
{
public:
    explicit RhythmPad (EscalaLabProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
private:
    int cellAt (int x) const;
    EscalaLabProcessor& proc;
    bool paintValue = true;
    int lastCell = -1;
};

// Zona de donde arrastras la melodía hacia FL Studio.
class DragZone : public juce::Component
{
public:
    DragZone (EscalaLabProcessor& p, int whatToExport = 0, juce::String t = {}) : proc (p), what (whatToExport), title (std::move (t)) {}
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override { moved = false; }
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick, onRejected;   // clic sin arrastrar / nadie aceptó el archivo
    void mouseEnter (const juce::MouseEvent&) override { setMouseCursor (juce::MouseCursor::DraggingHandCursor); hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
private:
    EscalaLabProcessor& proc;
    int what = 0;
    juce::String title;
    bool dragging = false, hover = false, moved = false;
};

// Botón de una capa (melodía, acordes, bajo, arpegio):
// clic = prender / apagar, clic derecho = escuchar solo esa, arrastrar = MIDI de esa capa a FL.
class LayerButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    LayerButton (EscalaLabProcessor& p, int layerIndex) : proc (p), layer (layerIndex) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { moved = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    std::function<void (int)> onRejected;   // nadie aceptó el archivo
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    int count = 0;              // notas en esta capa (para mostrar si está vacía)
private:
    EscalaLabProcessor& proc;
    int layer = 0;
    bool hover = false, moved = false, dragging = false;
};

// Pantalla de inicio con el logo (se desvanece sola).
class SplashScreen : public juce::Component, private juce::Timer
{
public:
    explicit SplashScreen (juce::Image img) : logo (std::move (img)) { startTimerHz (60); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override { dismiss(); }
    std::function<void()> onDone;
private:
    void timerCallback() override;
    void dismiss();
    juce::Image logo;
    double t = 0.0;
    bool leaving = false;
};

// Aviso encima de la pantalla que no bloquea nada: se quita con un clic o solo.
// (Las ventanas de aviso normales se pueden quedar escondidas detrás de FL y parece que el plugin se trabó.)
class NotePanel : public juce::Component, private juce::Timer
{
public:
    void show (const juce::String& newTitle, const juce::String& newText, int seconds);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override { setVisible (false); }
private:
    void timerCallback() override { stopTimer(); setVisible (false); }
    juce::String title, text;
};

// Lo que se ve mientras arrastras un MIDI hacia FL.
class DragMiniView : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

class EscalaLabEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        public FileDrag::Host,
                        private juce::Timer
{
public:
    explicit EscalaLabEditor (EscalaLabProcessor&);
    ~EscalaLabEditor() override;

    // Mientras arrastras un MIDI, la ventana se hace chiquita para dejar a la vista el Channel Rack y el Piano roll.
    void fileDragStarted() override;
    void fileDragEnded() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    void showSongPanel (bool show);
    void showVoicePanel (bool show);

private:
    void timerCallback() override;
    void updateScaleInfo();
    void updateVariationButtons();
    void saveMidi();
    void previewNote (int pitch);
    void togglePlayFromKey();
    void loadMidiFile (const juce::File& f);
    bool isMouseOnTop() const;
    bool isTypingInTextBox() const;
    bool enterWasDown = false, wasTyping = false, settingBpmFromCode = false;
    juce::uint32 lastKeyToggle = 0;

    EscalaLabProcessor& proc;
    Theme::GlassLookAndFeel glassLnf;
    using ComboAttach = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;

    juce::Label rootLabel, scale1Label, scale2Label, notesLabel, feeling1, feeling2;
    juce::ComboBox rootBox, scale1Box, scale2Box;
    std::unique_ptr<ComboAttach> rootAtt, scale1Att, scale2Att;

    juce::TextButton generateButton { "Generar melodias" };
    std::array<juce::TextButton, EscalaLabProcessor::numVariations> variationButtons;
    Theme::PlayButton playButton;
    juce::TextButton stopButton, clearButton { "Limpiar" }, saveButton { "Guardar .mid" };
    juce::TextButton likeButton { "Me gusta" }, dislikeButton { "No me gusta" };
    juce::ComboBox presetBox;
    juce::TextButton savePresetButton { "+" }, midiHelpButton { "MIDI directo a FL" }, copyButton { "Copiar para FL" };
    bool copyHelpShown = false;
    NotePanel notePanel;
    DragMiniView miniView;
    juce::Rectangle<int> sizeBeforeDrag;   // vacío si no se está arrastrando
    juce::Label swingLabel, humanizeLabel;
    juce::Slider swingSlider, humanizeSlider;
    std::unique_ptr<SliderAttach> swingAtt, humanizeAtt;
    juce::ToggleButton chordsToggle { "Acordes" };
    std::unique_ptr<ButtonAttach> chordsAtt;
    void refreshPresetBox();
    void askPresetName();
    void showMidiHelp();
    void showCopyMenu();
    void copyForFL (int what, bool afterFailedDrag = false);   // 0 = todo, 1..4 = una capa
    void updateLikeButtons();

    juce::Label barsLabel, octaveLabel, densityLabel, jumpsLabel, volumeLabel, styleNameLabel, bpmLabel, descLabel;
    juce::ComboBox styleBox;
    std::unique_ptr<ComboAttach> styleAtt;
    juce::Slider bpmSlider;
    std::unique_ptr<SliderAttach> bpmAtt;
    juce::ToggleButton followHostToggle { "Seguir FL" };
    std::unique_ptr<ButtonAttach> followHostAtt;
    juce::ToggleButton playWithHostToggle { "Sonar con FL" };
    std::unique_ptr<ButtonAttach> playWithHostAtt;
    juce::ComboBox barsBox;
    juce::Slider octaveSlider, densitySlider, jumpsSlider, volumeSlider;
    std::unique_ptr<ComboAttach> barsAtt;
    std::unique_ptr<SliderAttach> octaveAtt, densityAtt, jumpsAtt, volumeAtt;

    juce::Label rhythmLabel;
    juce::ToggleButton useRhythmToggle { "Usar mi ritmo" };
    std::unique_ptr<ButtonAttach> useRhythmAtt;
    RhythmPad rhythmPad;

    PianoRoll roll;
    juce::Viewport rollViewport;
    LoopRuler loopRuler { proc, roll };
    // Editar las notas seleccionadas
    juce::TextButton selectAllButton { "Seleccionar todas" }, shorterButton { "- Mas cortas" }, longerButton { "+ Mas largas" },
                     deleteButton { "Borrar" }, copyNotesButton { "Copiar" }, pasteNotesButton { "Pegar" }, undoButton { "Deshacer" }, redoButton { "Rehacer" }, fullLoopButton { "Repetir toda" };
    juce::Label selectionLabel;
    void updateEditButtons();
    juce::TooltipWindow tooltips { this, 600 };
    DragZone dragZone { proc, 0, juce::String::fromUTF8 ("\xe2\x86\x97  Arrastra a FL Studio (MIDI)") };
    LayerButton layerButtons[Pattern::numLayers] { { proc, 0 }, { proc, 1 }, { proc, 2 }, { proc, 3 } };
    juce::TextButton allLayersButton { "Todas" };
    juce::Label layersLabel;
    // A partir de la melodía que te gustó: variarla, cambiarle el ritmo o las notas, y regresar a las de antes
    juce::TextButton remixButton { "Variar esta" }, newRhythmButton { "Otro ritmo" }, newNotesButton { "Otras notas" }, backButton, forwardButton;
    void updateLayerButtons();
    std::unique_ptr<SplashScreen> splash;
    juce::Label tipLabel;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton songButton { "Analizar cancion" };
    juce::ComboBox soundBox;
    std::unique_ptr<ComboAttach> soundAtt;
    juce::Image logo;
    SongPanel songPanel { proc };
    VoicePanel voicePanel { proc };
    juce::TextButton voiceButton { "Voz a MIDI" };
    int lastPatternVersion = -1, lastLayersOn = -1;
    std::array<bool, 12> lastMask1 {}, lastMask2 {};
    int lastRoot = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EscalaLabEditor)
};
