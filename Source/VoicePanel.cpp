#include "VoicePanel.h"
#include "AiSeparator.h"
#include "Theme.h"

// ================= MicRecorder =================
juce::String MicRecorder::open (const juce::String& inputName)
{
    if (! opened)
    {
        auto err = dm.initialise (1, 0, nullptr, false);
        if (err.isNotEmpty()) return err;
        opened = true;
        dm.addAudioCallback (this);
    }
    if (inputName.isNotEmpty())
    {
        auto setup = dm.getAudioDeviceSetup();
        if (setup.inputDeviceName != inputName)
        {
            setup.inputDeviceName = inputName;
            setup.outputDeviceName = {};
            setup.useDefaultInputChannels = true;
            auto err = dm.setAudioDeviceSetup (setup, true);
            if (err.isNotEmpty()) return err;
        }
    }
    if (dm.getCurrentAudioDevice() == nullptr) return "No encontre ningun microfono.";
    return {};
}

void MicRecorder::close()
{
    if (! opened) return;
    recording = false;
    dm.removeAudioCallback (this);
    dm.closeAudioDevice();
    opened = false;
}

juce::StringArray MicRecorder::inputNames()
{
    if (auto* t = dm.getCurrentDeviceTypeObject()) { t->scanForDevices(); return t->getDeviceNames (true); }
    return {};
}

juce::String MicRecorder::currentInputName() { return dm.getAudioDeviceSetup().inputDeviceName; }

void MicRecorder::startRecording()
{
    recording = false;
    const int maxSamples = (int) (rate.load() * 60.0 * 5.0); // hasta 5 minutos
    if ((int) data.size() < maxSamples) data.assign ((size_t) maxSamples, 0.0f);
    written = 0;
    recording = true;
}

void MicRecorder::stopRecording() { recording = false; }

void MicRecorder::copyRecent (std::vector<float>& dst, int n)
{
    n = juce::jmin (n, (int) ring.size());
    dst.resize ((size_t) n);
    const int pos = ringPos.load();
    for (int i = 0; i < n; ++i)
        dst[(size_t) i] = ring[(size_t) ((pos - n + i + (int) ring.size()) % (int) ring.size())];
}

void MicRecorder::audioDeviceAboutToStart (juce::AudioIODevice* d) { rate = d->getCurrentSampleRate(); }

void MicRecorder::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOut; ++ch) if (out[ch] != nullptr) juce::FloatVectorOperations::clear (out[ch], n);
    int valid = 0;
    for (int ch = 0; ch < numIn; ++ch) if (in[ch] != nullptr) ++valid;
    if (valid == 0) return;

    const bool rec = recording.load();
    int w = written.load();
    int rp = ringPos.load();
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        float s = 0.0f;
        for (int ch = 0; ch < numIn; ++ch) if (in[ch] != nullptr) s += in[ch][i];
        s /= (float) valid;
        peak = juce::jmax (peak, std::abs (s));
        ring[(size_t) rp] = s;
        rp = (rp + 1) % (int) ring.size();
        if (rec && w < (int) data.size()) data[(size_t) w++] = s;
    }
    ringPos = rp;
    if (rec) written = w;
    float l = level.load();
    if (peak > l) level = peak;
}

// ================= VoiceJob =================
void VoiceJob::run()
{
    if (file.existsAsFile())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
        if (r == nullptr) { error = "No pude abrir el archivo."; done = true; return; }
        rate = r->sampleRate;
        const int n = (int) juce::jmin (r->lengthInSamples, (juce::int64) (rate * 60.0 * 7.0));
        const int chs = (int) juce::jlimit (1u, 2u, r->numChannels);
        juce::AudioBuffer<float> buf (chs, n);
        r->read (&buf, 0, n, 0, true, chs > 1);

        if (separateVoice && AiSeparator::isAvailable())
        {
            separating = true;
            auto res = AiSeparator::separate (buf, rate, [this] (float p) { progress = 0.85f * p; }, [this] { return threadShouldExit(); });
            separating = false;
            if (threadShouldExit()) return;
            if (! res.ok) { error = res.error; done = true; return; }
            auto& v = res.stems[AiSeparator::vocals];
            rate = AiSeparator::modelRate;
            mono.assign ((size_t) v.getNumSamples(), 0.0f);
            for (int i = 0; i < v.getNumSamples(); ++i) mono[(size_t) i] = 0.5f * (v.getSample (0, i) + v.getSample (1, i));
        }
        else
        {
            mono.assign ((size_t) n, 0.0f);
            for (int ch = 0; ch < chs; ++ch)
                for (int i = 0; i < n; ++i) mono[(size_t) i] += buf.getSample (ch, i) / (float) chs;
        }
    }
    progress = 0.88f;
    curve = MelodyDetector::track (mono.data(), (int) mono.size(), rate, [this] { return threadShouldExit(); });
    progress = 1.0f;
    done = true;
}

// ================= VoicePanel =================
VoicePanel::VoicePanel (EscalaLabProcessor& p) : proc (p)
{
    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffff4d6a));
    recordButton.setTooltip ("Graba tu tarareo o un instrumento (tecla R)");
    recordButton.onClick = [this] { toggleRecording(); };
    fileButton.setTooltip ("Escoge un WAV/MP3 con la melodia (o una cancion completa)");
    fileButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Escoge un audio", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
        juce::Component::SafePointer<VoicePanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe] (const juce::FileChooser& fc)
            {
                if (safe != nullptr && fc.getResult().existsAsFile()) safe->loadFile (fc.getResult(), false);
            });
    };
    pasteButton.setColour (juce::TextButton::buttonColourId, Theme::neon);
    pasteButton.onClick = [this]
    {
        if (! hasResult || result.pattern.notes.empty()) return;
        proc.stopPreview();
        proc.setPattern (result.pattern);
        status = "Listo: " + juce::String (result.numNotes) + " notas pegadas en la variacion " + juce::String (proc.getSelectedVariation() + 1) + ".";
        if (onPasted) onPasted();
    };
    playButton.setTooltip ("Escucha las notas que encontre, antes de pegarlas");
    playButton.onClick = [this] { proc.togglePreview(); };
    stopButton.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xa0"));
    stopButton.setTooltip ("Detener y regresar al inicio");
    stopButton.onClick = [this] { proc.stopPreview(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    cancelButton.onClick = [this] { job.reset(); stopTimer(); startTimerHz (20); status = "Cancelado."; updateButtons(); repaint(); };
    useKeyButton.onClick = [this]
    {
        SongAnalysis a;
        a.root = result.keyRoot; a.minor = result.keyMinor;
        proc.applySongKey (a);
        status = "Escala cambiada a " + SongAnalyzer::keyName (a.root, a.minor) + ".";
        redetect();
    };
    octDown.onClick = [this] { octaveShift = juce::jmax (-2, octaveShift - 1); redetect(); };
    octUp.onClick = [this] { octaveShift = juce::jmin (2, octaveShift + 1); redetect(); };

    quantBox.addItemList ({ "Libre (como lo cantaste)", "1/16 (preciso)", "1/8 (mas simple)" }, 1);
    quantBox.setSelectedItemIndex (1, juce::dontSendNotification);
    quantBox.onChange = [this] { redetect(); };
    snapToggle.setToggleState (false, juce::dontSendNotification);
    snapToggle.setTooltip ("Si una nota quedo fuera de la escala elegida, la mueve a la mas cercana");
    snapToggle.onClick = [this] { redetect(); };
    songToggle.setTooltip ("Si es una cancion con musica, primero saco la voz con IA y luego leo su melodia");
    sensSlider.setRange (0.0, 1.0, 0.01);
    sensSlider.setValue (0.5, juce::dontSendNotification);
    sensSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    sensSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    sensSlider.setTooltip ("Mas a la derecha = agarra notas mas suaves");
    sensSlider.onDragEnd = [this] { redetect(); };
    sensSlider.onValueChange = [this] { if (! sensSlider.isMouseButtonDown()) redetect(); };
    micBox.onChange = [this]
    {
        auto err = mic.open (micBox.getText());
        micError = err;
        repaint();
    };

    for (auto* l : { &sensLabel, &quantLabel, &octLabel, &micLabel })
    {
        l->setColour (juce::Label::textColourId, Theme::textDim);
        l->setFont (juce::FontOptions (12.0f));
    }
    sensLabel.setText ("Sensibilidad", juce::dontSendNotification);
    quantLabel.setText ("Acomodar al ritmo", juce::dontSendNotification);
    micLabel.setText ("Microfono", juce::dontSendNotification);

    for (auto* c : std::initializer_list<juce::Component*> { &recordButton, &fileButton, &pasteButton, &closeButton, &useKeyButton, &octDown, &octUp,
                                                             &micBox, &quantBox, &snapToggle, &songToggle, &sensSlider, &sensLabel, &quantLabel,
                                                             &octLabel, &micLabel, &midiChip, &cancelButton, &playButton, &stopButton })
        addAndMakeVisible (c);
    octLabel.setText ("Octava 0", juce::dontSendNotification);
    updateButtons();
}

VoicePanel::~VoicePanel()
{
    stopTimer();
    job.reset();
    mic.close();
}

void VoicePanel::visibilityChanged()
{
    if (isVisible())
    {
        openMic();
        songToggle.setEnabled (AiSeparator::isAvailable());
        if (! AiSeparator::isAvailable()) songToggle.setToggleState (false, juce::dontSendNotification);
        startTimerHz (20);
    }
    else
    {
        if (mic.isRecording()) toggleRecording();
        mic.close();
        stopTimer();
        proc.setAudition (nullptr);
    }
}

void VoicePanel::openMic()
{
    micError = mic.open();
    micBox.clear (juce::dontSendNotification);
    auto names = mic.inputNames();
    micBox.addItemList (names, 1);
    const int idx = names.indexOf (mic.currentInputName());
    if (idx >= 0) micBox.setSelectedItemIndex (idx, juce::dontSendNotification);
    updateButtons();
}

void VoicePanel::toggleRecording()
{
    if (job != nullptr) return;
    if (mic.isRecording())
    {
        mic.stopRecording();
        const int n = mic.getNumRecorded();
        if (n < mic.getRate() * 0.5) { status = "La grabacion es muy corta."; updateButtons(); repaint(); return; }
        fixedBpm = 0.0;
        auto j = std::make_unique<VoiceJob>();
        j->mono.assign (mic.getData(), mic.getData() + n);
        j->rate = mic.getRate();
        sourceName = "Tu grabacion (" + juce::String (n / mic.getRate(), 1) + " s)";
        startJob (std::move (j));
    }
    else
    {
        if (! mic.isOpen()) openMic();
        if (! mic.isOpen()) { status = "No pude abrir el microfono: " + micError; repaint(); return; }
        liveCurve.clear();
        hasResult = false;
        status = {};
        mic.startRecording();
    }
    updateButtons();
    repaint();
}

void VoicePanel::loadFile (const juce::File& f, bool alreadyIsolated, double songBpm, int octave)
{
    if (job != nullptr) return;
    fixedBpm = songBpm;
    octaveShift = juce::jlimit (-2, 2, octave);
    if (mic.isRecording()) mic.stopRecording();
    auto j = std::make_unique<VoiceJob>();
    j->file = f;
    j->separateVoice = ! alreadyIsolated && songToggle.getToggleState() && AiSeparator::isAvailable();
    sourceName = f.getFileName();
    startJob (std::move (j));
}

void VoicePanel::startJob (std::unique_ptr<VoiceJob> j)
{
    hasResult = false;
    status = {};
    proc.stopPreview();
    proc.setAudition (nullptr);
    job = std::move (j);
    job->startThread (juce::Thread::Priority::low);
    startTimerHz (20);
    updateButtons();
    repaint();
}

void VoicePanel::jobFinished()
{
    if (job->error.isNotEmpty())
    {
        status = job->error;
        job.reset();
        updateButtons();
        repaint();
        return;
    }
    curve = std::move (job->curve);
    job.reset();
    hasResult = true;
    redetect();
    status = result.numNotes > 0 ? "Encontre " + juce::String (result.numNotes) + " notas. Revisalas y pegalas en el piano roll."
                                 : "No encontre notas claras. Prueba subir la sensibilidad o grabar mas cerca del micro.";
    updateButtons();
    repaint();
}

void VoicePanel::redetect()
{
    octLabel.setText ("Octava " + juce::String (octaveShift > 0 ? "+" : "") + juce::String (octaveShift), juce::dontSendNotification);
    if (! hasResult) return;
    DetectOptions o;
    o.bpm = currentBpm();
    o.quantize = quantBox.getSelectedItemIndex();
    o.snapToScale = snapToggle.getToggleState();
    // si viene del lector de canciones manda la escala de la canción, no la que tengas puesta
    const auto& song = proc.lastAnalysis;
    o.scaleMask = fixedBpm > 0 && song.ok ? Scales::mask (song.root, song.minor ? 1 : 0) : proc.getCombinedMask();
    o.octaveShift = octaveShift;
    o.sensitivity = (float) sensSlider.getValue();
    result = MelodyDetector::toNotes (curve, o);
    if (isVisible()) proc.setAudition (&result.pattern);
    // MIDI para arrastrar
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoy-Lab").getChildFile ("MonoBoy_voz_a_midi.mid");
    f.getParentDirectory().createDirectory();
    if (! result.pattern.notes.empty() && MelodyGenerator::writeMidiFile (result.pattern, o.bpm, f, 1)) midiChip.setFile (f);
    else midiChip.setFile ({});
    useKeyButton.setButtonText ("Usar " + SongAnalyzer::keyName (result.keyRoot, result.keyMinor));
    updateButtons();
    repaint();
}

void VoicePanel::updateButtons()
{
    const bool canListen = hasResult && job == nullptr && ! mic.isRecording() && ! result.pattern.notes.empty();
    playButton.setVisible (canListen);
    stopButton.setVisible (canListen);
    playButton.setButtonText (proc.isPreviewing() ? "Pausa (Espacio)" : "Escuchar (Espacio)");
    const bool busy = job != nullptr;
    const bool rec = mic.isRecording();
    recordButton.setButtonText (rec ? juce::String::fromUTF8 ("\xe2\x96\xa0 Detener") : juce::String::fromUTF8 ("\xe2\x97\x8f Grabar"));
    recordButton.setEnabled (! busy);
    fileButton.setEnabled (! busy && ! rec);
    cancelButton.setVisible (busy);
    pasteButton.setEnabled (hasResult && result.numNotes > 0 && ! busy);
    useKeyButton.setVisible (hasResult && result.numNotes >= 4 && ! busy);
    midiChip.setVisible (hasResult && result.numNotes > 0 && ! busy);
}

void VoicePanel::timerCallback()
{
    playButton.setButtonText (proc.isPreviewing() ? "Pausa (Espacio)" : "Escuchar (Espacio)");
    if (job != nullptr)
    {
        if (job->done.load()) { jobFinished(); return; }
        repaint (previewArea());
        return;
    }
    if (mic.isOpen())
    {
        shownLevel = juce::jmax (mic.getLevel(), shownLevel * 0.85f);
        mic.copyRecent (recentBuf, (int) (mic.getRate() * 0.08));
        liveMidi = MelodyDetector::pitchOf (recentBuf.data(), (int) recentBuf.size(), mic.getRate());
        // solo redibuja lo que cambia (medidor y nota en vivo), para no cargar a FL
        repaint (juce::Rectangle<int> (22, 50, getWidth() / 2 - 30, 170));
        if (mic.isRecording())
        {
            liveCurve.push_back (liveMidi);
            if (liveCurve.size() > 2000) liveCurve.erase (liveCurve.begin(), liveCurve.begin() + 500);
            repaint (previewArea());
        }
    }
}

juce::Rectangle<int> VoicePanel::previewArea() const
{
    return { 24, 232, getWidth() - 48, getHeight() - 232 - 70 };
}

void VoicePanel::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent == this && ! hasResult && job == nullptr && ! mic.isRecording() && previewArea().contains (e.getPosition()))
        fileButton.triggerClick();
}

void VoicePanel::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (Theme::bg);
    g.fillRoundedRectangle (area, 14.0f);
    Theme::drawNeonPanel (g, area.reduced (8.0f), 14.0f);

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("Voz a MIDI", 22, 14, 300, 26, juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Tararea, canta o toca una melodia (una nota a la vez) y te la pongo en el piano roll para que la corrijas.",
                130, 16, getWidth() - 260, 22, juce::Justification::centredLeft);

    // ---- Tarjeta del micro ----
    auto micCard = juce::Rectangle<float> (22.0f, 50.0f, getWidth() * 0.5f - 30.0f, 170.0f);
    Theme::drawGlass (g, micCard, 12.0f, Theme::neon, 0.5f);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("1. Graba con el micro", (int) micCard.getX() + 14, 56, 300, 20, juce::Justification::centredLeft);

    // medidor de nivel
    auto meter = juce::Rectangle<float> (micCard.getX() + 150, 136, micCard.getWidth() - 170, 10);
    Theme::drawPill (g, meter, 5.0f, false, false, false);
    const float lv = juce::jlimit (0.0f, 1.0f, std::sqrt (shownLevel));
    g.setGradientFill (juce::ColourGradient (Theme::neonDark, meter.getX(), 0, lv > 0.9f ? Theme::noteOut : Theme::neon, meter.getRight(), 0, false));
    g.fillRoundedRectangle (meter.withWidth (juce::jmax (8.0f, meter.getWidth() * lv)).reduced (1.0f), 4.0f);

    // nota en vivo
    g.setColour (liveMidi > 0 ? Theme::neon : Theme::textDim);
    g.setFont (juce::FontOptions (34.0f, juce::Font::bold));
    g.drawText (MelodyDetector::noteName (liveMidi), (int) micCard.getX() + 150, 150, 140, 44, juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f));
    if (micError.isNotEmpty())
    {
        g.setColour (Theme::noteOut);
        g.drawFittedText ("Microfono: " + micError + "  (Revisa en Windows: Configuracion > Privacidad > Microfono)",
                          (int) micCard.getX() + 14, 196, (int) micCard.getWidth() - 28, 22, juce::Justification::centredLeft, 2);
    }
    else if (mic.isRecording())
    {
        g.setColour (juce::Colour (0xffff4d6a));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8f GRABANDO  ") + juce::String (mic.getNumRecorded() / mic.getRate(), 1) + " s",
                    (int) micCard.getX() + 290, 160, 180, 24, juce::Justification::centredLeft);
    }
    else
        g.drawText ("Tip: tararea 'da da da' al ritmo de tu beat (" + juce::String (juce::roundToInt (proc.getEffectiveBpm())) + " BPM, el de arriba) y cada nota cae en su lugar.", (int) micCard.getX() + 14, 196, (int) micCard.getWidth() - 28, 18,
                    juce::Justification::centredLeft);

    // ---- Tarjeta del archivo ----
    auto fileCard = juce::Rectangle<float> (getWidth() * 0.5f + 8.0f, 50.0f, getWidth() * 0.5f - 30.0f, 170.0f);
    Theme::drawGlass (g, fileCard, 12.0f, Theme::accent1, 0.5f);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("o 2. Suelta un audio aqui", (int) fileCard.getX() + 14, 56, 300, 20, juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText ("Una nota de voz, un tarareo, una flauta, una guitarra... Si es una cancion completa, activa la casilla y saco la voz con IA primero.",
                      (int) fileCard.getX() + 14, 120, (int) fileCard.getWidth() - 28, 34, juce::Justification::centredLeft, 2);
    if (! AiSeparator::isAvailable())
    {
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("(Para separar la voz, instala el paquete opcional MonoBoy-Lab IA.)", (int) fileCard.getX() + 14, 194, (int) fileCard.getWidth() - 28, 16, juce::Justification::centredLeft);
    }

    // ---- Vista previa ----
    auto pv = previewArea().toFloat();
    g.setColour (juce::Colour (0xff0a0e0c));
    g.fillRoundedRectangle (pv, 10.0f);
    g.setColour (Theme::neon.withAlpha (0.25f));
    g.drawRoundedRectangle (pv, 10.0f, 1.0f);

    if (job != nullptr)
    {
        const float pr = job->progress.load();
        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ((job->separating.load() ? "Sacando la voz con IA...  " : "Escuchando las notas...  ") + juce::String ((int) (pr * 100)) + "%",
                    pv.withSizeKeepingCentre (pv.getWidth(), 30).translated (0, -20), juce::Justification::centred);
        auto bar = pv.withSizeKeepingCentre (pv.getWidth() * 0.5f, 14.0f).translated (0, 14);
        Theme::drawPill (g, bar, 7.0f, false, false, false);
        g.setGradientFill (juce::ColourGradient (Theme::neonDark, bar.getX(), 0, Theme::neon, bar.getRight(), 0, false));
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (14.0f, bar.getWidth() * pr)).reduced (1.5f), 6.0f);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (sourceName, pv.withSizeKeepingCentre (pv.getWidth(), 20).translated (0, 40), juce::Justification::centred);
        return;
    }

    if (mic.isRecording())
    {
        // línea de altura en vivo
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Asi va tu melodia:", pv.reduced (12, 8), juce::Justification::topLeft);
        const int n = (int) liveCurve.size();
        const float pxPer = 3.0f;
        const int shown = juce::jmin (n, (int) (pv.getWidth() / pxPer) - 4);
        float lo = 100, hi = 0;
        for (int i = n - shown; i < n; ++i) if (liveCurve[(size_t) i] > 0) { lo = juce::jmin (lo, liveCurve[(size_t) i]); hi = juce::jmax (hi, liveCurve[(size_t) i]); }
        if (hi < lo) { lo = 55; hi = 72; }
        lo -= 3; hi += 3;
        for (int i = n - shown; i < n; ++i)
        {
            const float m = liveCurve[(size_t) i];
            if (m <= 0) continue;
            const float x = pv.getX() + 6 + (i - (n - shown)) * pxPer;
            const float y = pv.getBottom() - 10 - (m - lo) / (hi - lo) * (pv.getHeight() - 30);
            g.setColour (Theme::note);
            g.fillEllipse (x - 2, y - 2, 4, 4);
        }
        return;
    }

    if (! hasResult)
    {
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (status.isNotEmpty() ? status : "Aqui vas a ver las notas que encuentre", pv, juce::Justification::centred);
        return;
    }

    // notas detectadas + la línea de altura detrás
    const auto& pt = result.pattern;
    int lo = 127, hi = 0;
    for (auto& n : pt.notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
    if (hi < lo) { lo = 55; hi = 72; }
    lo -= 2; hi += 2;
    auto inner = pv.reduced (10.0f, 26.0f).withTrimmedTop (4.0f);
    const float rowH = inner.getHeight() / (float) (hi - lo + 1);
    const auto& song = proc.lastAnalysis;
    const auto mask = fixedBpm > 0 && song.ok ? Scales::mask (song.root, song.minor ? 1 : 0) : proc.getCombinedMask();
    for (int m = lo; m <= hi; ++m)
    {
        const float y = inner.getBottom() - (m - lo + 1) * rowH;
        if (mask[(size_t) (m % 12)]) { g.setColour (Theme::neon.withAlpha (0.05f)); g.fillRect (inner.getX(), y, inner.getWidth(), rowH); }
        if (m % 12 == 0)
        {
            g.setColour (Theme::textDim);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (MelodyDetector::noteName ((float) m), (int) inner.getX(), (int) y, 40, (int) rowH, juce::Justification::centredLeft);
        }
    }
    const double steps = juce::jmax (16, pt.lengthSteps);
    const float pxStep = inner.getWidth() / (float) steps;
    for (int s = 0; s <= (int) steps; s += 4)
    {
        g.setColour (juce::Colours::white.withAlpha (s % 16 == 0 ? 0.12f : 0.04f));
        g.drawVerticalLine ((int) (inner.getX() + s * pxStep), inner.getY(), inner.getBottom());
    }
    // la línea de altura (en gris)
    const double stepSec = 60.0 / currentBpm() / 4.0;
    const double t0 = result.firstNoteSeconds;
    for (auto& f : curve)
    {
        if (f.midi <= 0) continue;
        const float x = inner.getX() + (float) ((f.time - t0) / stepSec) * pxStep;
        const float m = f.midi + 12.0f * octaveShift;
        if (x < inner.getX() || x > inner.getRight() || m < lo || m > hi + 1) continue;
        const float y = inner.getBottom() - (m - lo + 0.5f) * rowH;
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRect (x, y - 1.0f, 1.5f, 2.0f);
    }
    for (auto& n : pt.notes)
    {
        auto r = juce::Rectangle<float> (inner.getX() + (float) n.start * pxStep, inner.getBottom() - (n.pitch - lo + 1) * rowH,
                                         juce::jmax (3.0f, (float) n.length * pxStep - 1.0f), juce::jmax (3.0f, rowH - 1.0f));
        const bool in = mask[(size_t) (n.pitch % 12)];
        const auto col = in ? Theme::note : Theme::noteOut;
        Theme::drawGlow (g, r.getCentre(), r.getHeight() * 2.0f, col.withAlpha (0.12f));
        g.setColour (col);
        g.fillRoundedRectangle (r, juce::jmin (4.0f, rowH * 0.3f));
    }
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (sourceName + "  -  " + juce::String (result.numNotes) + " notas, " + juce::String (pt.lengthSteps / 16) + " compases a "
                    + juce::String (juce::roundToInt (currentBpm())) + " BPM" + (fixedBpm > 0 ? " (de la cancion)" : "") + ".  Rojo = fuera de tu escala.",
                pv.reduced (12, 6).withHeight (18), juce::Justification::centredLeft);
    g.setColour (Theme::accentBoth);
    g.drawText (status, (int) pv.getX() + 12, (int) pv.getBottom() - 22, (int) pv.getWidth() - 24, 18, juce::Justification::centredLeft);
}

void VoicePanel::resized()
{
    const int w = getWidth(), h = getHeight();
    closeButton.setBounds (w - 104, 8, 92, 34);
    const int mx = 36;
    recordButton.setBounds (mx, 84, 110, 44);
    micLabel.setBounds (mx + 136, 82, 80, 18);
    micBox.setBounds (mx + 136, 100, w / 2 - 30 - 170, 26);
    const int fx = w / 2 + 22;
    fileButton.setBounds (fx, 84, 150, 32);
    songToggle.setBounds (fx, 160, w / 2 - 60, 24);

    const int oy = h - 58;
    quantLabel.setBounds (24, oy - 2, 120, 16);
    quantBox.setBounds (24, oy + 14, 180, 28);
    snapToggle.setBounds (216, oy + 16, 170, 24);
    octLabel.setBounds (392, oy - 2, 80, 16);
    octDown.setBounds (392, oy + 14, 30, 28);
    octUp.setBounds (426, oy + 14, 30, 28);
    sensLabel.setBounds (468, oy - 2, 100, 16);
    sensSlider.setBounds (464, oy + 16, 120, 24);
    useKeyButton.setBounds (596, oy + 12, 150, 32);
    midiChip.setBounds (w - 24 - 200 - 140, oy + 6, 134, 44);
    pasteButton.setBounds (w - 24 - 200, oy + 8, 200, 40);
    stopButton.setBounds (previewArea().getRight() - 42, previewArea().getY() + 5, 34, 28);
    playButton.setBounds (stopButton.getX() - 156, previewArea().getY() + 5, 150, 28);
    cancelButton.setBounds (w / 2 - 50, previewArea().getBottom() - 50, 100, 30);
}
