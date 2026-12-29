#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "MelodyDetector.h"
#include "SongPanel.h"

// Graba del micrófono (aparte de FL, con su propio dispositivo de entrada).
class MicRecorder : public juce::AudioIODeviceCallback
{
public:
    ~MicRecorder() override { close(); }
    juce::String open (const juce::String& inputName = {}); // abre el mic (devuelve error o "")
    void close();
    bool isOpen() const { return opened; }
    juce::StringArray inputNames();
    juce::String currentInputName();

    void startRecording();
    void stopRecording();
    bool isRecording() const { return recording.load(); }
    int getNumRecorded() const { return written.load(); }
    const float* getData() const { return data.data(); }
    double getRate() const { return rate.load(); }
    float getLevel() { return level.exchange (0.0f); }
    // últimas muestras (aunque no esté grabando), para la nota en vivo
    void copyRecent (std::vector<float>& dst, int n);

    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override;
    void audioDeviceStopped() override {}

private:
    juce::AudioDeviceManager dm;
    bool opened = false;
    std::vector<float> data;
    std::array<float, 8192> ring {};
    std::atomic<int> ringPos { 0 };
    std::atomic<int> written { 0 };
    std::atomic<bool> recording { false };
    std::atomic<double> rate { 44100.0 };
    std::atomic<float> level { 0.0f };
};

// Procesa un audio (archivo o grabación) en segundo plano: separa la voz si hace falta y saca la línea de altura.
class VoiceJob : public juce::Thread
{
public:
    VoiceJob() : juce::Thread ("MonoBoy voz") {}
    ~VoiceJob() override { stopThread (30000); }
    void run() override;

    // entrada
    juce::File file;
    bool separateVoice = false;
    std::vector<float> mono;   // si no hay archivo
    double rate = 44100.0;
    // salida
    std::vector<PitchFrame> curve;
    juce::String error;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> separating { false };
    std::atomic<bool> done { false };
};

// Pantalla "Voz a MIDI": tararea (o toca) con el micro, o suelta un audio, y te pongo las notas en el piano roll.
class VoicePanel : public juce::Component, private juce::Timer
{
public:
    explicit VoicePanel (EscalaLabProcessor& p);
    ~VoicePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseUp (const juce::MouseEvent&) override;

    void loadFile (const juce::File& f, bool alreadyIsolated, double songBpm = 0.0, int octave = 0); // songBpm: si viene del lector
    void toggleRecording();
    bool isRecordingNow() const { return mic.isRecording(); }

    std::function<void()> onClose, onPasted;

private:
    void timerCallback() override;
    void startJob (std::unique_ptr<VoiceJob> j);
    void jobFinished();
    void redetect();
    void openMic();
    void updateButtons();
    juce::Rectangle<int> previewArea() const;

    EscalaLabProcessor& proc;
    MicRecorder mic;
    std::unique_ptr<VoiceJob> job;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<PitchFrame> curve;
    std::vector<float> liveCurve;   // nota en vivo mientras grabas
    std::vector<float> recentBuf;
    DetectedMelody result;
    bool hasResult = false;
    juce::String sourceName, status, micError;
    float liveMidi = 0.0f, shownLevel = 0.0f;
    int octaveShift = 0;
    double fixedBpm = 0.0;
    double currentBpm() const { return fixedBpm > 0 ? fixedBpm : proc.getEffectiveBpm(); }

    juce::TextButton recordButton { "Grabar" }, fileButton { "Elegir audio..." }, pasteButton { "Pegar en el piano roll" },
                     closeButton { "Cerrar" }, useKeyButton { "Usar esa escala" }, octDown { "-" }, octUp { "+" }, cancelButton { "Cancelar" }, stopButton;
    Theme::PlayButton playButton;
    juce::ComboBox micBox, quantBox;
    juce::ToggleButton snapToggle { "Ajustar a mi escala" }, songToggle { "Es una cancion completa (separar la voz con IA)" };
    juce::Slider sensSlider;
    juce::Label sensLabel, quantLabel, octLabel, micLabel;
    StemChip midiChip { "Arrastrar MIDI", juce::Colour (0xff3cff6a) };
};
