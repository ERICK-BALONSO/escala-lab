#include "SongPanel.h"
#include "Theme.h"
#include "AiSeparator.h"

namespace
{
    const char* solfege[] = { "Do", "Do#", "Re", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si" };
}

// ================= StemChip =================
void StemChip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const bool ready = file.existsAsFile();
    if (ready && hover) Theme::drawGlow (g, r.getCentre(), r.getWidth() * 0.6f, colour.withAlpha (0.25f));
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (ready ? 0.30f : 0.08f), r.getX(), r.getY(),
                                             colour.withAlpha (ready ? 0.10f : 0.03f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 10.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.12f), r.getX(), r.getY(),
                                             juce::Colours::white.withAlpha (0.0f), r.getX(), r.getCentreY(), false));
    g.fillRoundedRectangle (r.reduced (2.0f, 1.0f).withHeight (r.getHeight() * 0.45f), 8.0f);
    g.setColour (colour.withAlpha (ready ? (hover ? 1.0f : 0.75f) : 0.25f));
    g.drawRoundedRectangle (r, 10.0f, 1.4f);

    g.setColour (ready ? Theme::text : Theme::textDim);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (name, r.reduced (10, 4).withTrimmedBottom (r.getHeight() * 0.4f), juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (ready ? juce::String::fromUTF8 (onToMidi ? "\xe2\x86\x97 arrastrala" : "\xe2\x86\x97 arrastrala a FL") : "...", r.reduced (10, 4).withTrimmedTop (r.getHeight() * 0.5f),
                juce::Justification::centredLeft);

    if (ready && onToMidi)
    {
        const auto m = midiArea().toFloat();
        Theme::drawPill (g, m, m.getHeight() * 0.45f, false, overMidi, false);
        Theme::drawNeonRim (g, m, m.getHeight() * 0.45f, colour, overMidi ? 1.0f : 0.6f);
        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText ("Sacar MIDI", m.toNearestInt(), juce::Justification::centred);
    }
}

void StemChip::mouseMove (const juce::MouseEvent& e)
{
    const bool over = onToMidi && file.existsAsFile() && midiArea().contains (e.getPosition());
    if (over != overMidi) { overMidi = over; repaint(); }
    setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
}

void StemChip::mouseUp (const juce::MouseEvent& e)
{
    const bool wasDrag = dragging || e.getDistanceFromDragStart() >= 6;
    dragging = false;
    if (! wasDrag && onToMidi && file.existsAsFile() && midiArea().contains (e.getPosition()))
        onToMidi (file);
}

void StemChip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! file.existsAsFile() || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
        [safe = juce::Component::SafePointer<StemChip> (this)] { if (safe) safe->dragging = false; });
}

// ================= FullMidiChip =================
void FullMidiChip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.5f);
    const float corner = r.getHeight() * 0.3f;
    Theme::drawPill (g, r, corner, false, hover, false);
    if (working)
    {
        g.setColour (Theme::neon.withAlpha (0.25f));
        g.fillRoundedRectangle (r.withWidth (juce::jmax (corner * 2.0f, r.getWidth() * progress)), corner);
    }
    Theme::drawNeonRim (g, r, corner, Theme::neon, hover ? 1.0f : 0.6f);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    const auto label = working ? "Sacando MIDI " + juce::String ((int) (progress * 100.0f)) + "% (clic = detener)"
                     : file.existsAsFile() ? juce::String ("Arrastra el MIDI completo a FL")
                                           : juce::String ("Sacar MIDI de toda la cancion");
    g.drawFittedText (label, getLocalBounds().reduced (8, 2), juce::Justification::centred, 1);
    setMouseCursor (file.existsAsFile() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor);
}

void FullMidiChip::mouseUp (const juce::MouseEvent& e)
{
    dragging = false;
    if (! file.existsAsFile() && getLocalBounds().contains (e.getPosition()) && onClick) onClick();
}

void FullMidiChip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! file.existsAsFile() || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
        [safe = juce::Component::SafePointer<FullMidiChip> (this)] { if (safe) safe->dragging = false; });
}

struct SongPanel::FullMidiJob : public juce::Thread
{
    FullMidiJob (juce::File f, std::function<void (MidiTranscriber::Result)> d)
        : juce::Thread ("MonoBoy MIDI completo"), song (std::move (f)), done (std::move (d)) {}
    ~FullMidiJob() override { stopThread (10000); }
    void run() override
    {
        auto r = MidiTranscriber::transcribe (song, [this] (float p) { progress = p; }, [this] { return threadShouldExit(); });
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([d = done, r = std::move (r)] { d (r); });
    }
    std::atomic<float> progress { 0.0f };
    juce::File song;
    std::function<void (MidiTranscriber::Result)> done;
};

// ================= SongPanel =================
SongPanel::SongPanel (EscalaLabProcessor& p) : proc (p)
{


    useAllButton.onClick = [this]
    {
        proc.applySongKey (proc.lastAnalysis);
        proc.applySongBpm (proc.lastAnalysis);
        proc.applySongRhythm (proc.lastAnalysis);
        proc.generateVariations();
        appliedLabel.setText ("Listo: escala, BPM y ritmo aplicados, y 8 melodias nuevas creadas.", juce::dontSendNotification);
    };
    useKeyButton.onClick = [this] { proc.applySongKey (proc.lastAnalysis); appliedLabel.setText ("Escala aplicada al piano roll.", juce::dontSendNotification); };
    useBpmButton.onClick = [this] { proc.applySongBpm (proc.lastAnalysis); appliedLabel.setText ("BPM aplicado.", juce::dontSendNotification); };
    useRhythmButton.onClick = [this] { proc.applySongRhythm (proc.lastAnalysis); appliedLabel.setText ("Ritmo copiado a tu pad de ritmo.", juce::dontSendNotification); };
    anotherButton.onClick = [this] { chooseFile(); };
    swapButton.onClick = [this]
    {
        auto& an = proc.lastAnalysis;
        const int rel = an.minor ? (an.root + 3) % 12 : (an.root + 9) % 12;
        an.root = rel; an.minor = ! an.minor;
        updateVisibility();
        repaint();
    };
    altButton.setTooltip ("La otra escala que mas se parece a tu cancion");
    altButton.onClick = [this]
    {
        auto& an = proc.lastAnalysis;
        std::swap (an.root, an.altRoot);
        std::swap (an.minor, an.altMinor);
        updateVisibility();
        repaint();
    };
    folderButton.onClick = [this] { if (proc.lastAnalysis.drums.existsAsFile()) proc.lastAnalysis.drums.revealToUser(); };
    cancelButton.onClick = [this] { job.reset(); analysisDone = false; updateVisibility(); repaint(); };
    stopStemsButton.onClick = [this] { job.reset(); stemsMode = false; updateVisibility(); repaint(); };
    separateButton.setColour (juce::TextButton::buttonColourId, Theme::neon);
    separateButton.onClick = [this] { startStems(); };
    voiceMidiButton.setColour (juce::TextButton::buttonColourId, Theme::neon);
    voiceMidiButton.setTooltip ("Saca la melodia que canta la voz y la pone en el piano roll para que la corrijas");
    voiceMidiButton.onClick = [this]
    {
        const auto& an = proc.lastAnalysis;
        const auto f = an.vocals.existsAsFile() ? an.vocals : an.melodic;
        if (f.existsAsFile() && onMelodyFromFile) onMelodyFromFile (f);
    };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    // "Sacar MIDI" en cada pista con notas: la manda al detector de melodías sin guardar nada
    // las pistas con varias notas a la vez van al lector con IA (si está instalado), que las separa en capas
    auto toMidi = [this] (int octave)
    {
        return [this, octave] (juce::File f)
        {
            if (MidiTranscriber::isAvailable() && f != proc.lastAnalysis.vocals) startLayers (f);
            else if (onStemToMidi) onStemToMidi (f, octave);
        };
    };
    vocalsChip.onToMidi = toMidi (0);
    bassChip.onToMidi = toMidi (1);      // el bajo sube una octava para que se vea en el piano roll
    melodicChip.onToMidi = toMidi (0);
    instChip.onToMidi = toMidi (0);

    layersButton.setColour (juce::TextButton::buttonColourId, Theme::accent1);
    layersButton.setTooltip ("Saca melodia, acordes, bajo y arreglos de la cancion y los pone en el piano roll, cada uno en su capa. Ahi los escuchas juntos o separados.");
    layersButton.onClick = [this] { startLayers(); };
    partLabel.setText ("Parte:", juce::dontSendNotification);
    partLabel.setColour (juce::Label::textColourId, Theme::textDim);
    partBox.setTooltip ("Que parte de la cancion pasar al piano roll");
    lengthBox.addItemList ({ "4 compases", "8 compases", "16 compases" }, 1);
    lengthBox.setSelectedId (2, juce::dontSendNotification);
    lengthBox.onChange = [this] { refreshPartBox(); };
    layersStatus.setColour (juce::Label::textColourId, Theme::accentBoth);
    layersStatus.setFont (juce::FontOptions (12.0f));
    layersStatus.setJustificationType (juce::Justification::topLeft);

    fullMidiChip.setTooltip ("Saca las notas de toda la cancion, con cada instrumento en su propia pista MIDI");
    fullMidiChip.onClick = [this] { toggleFullMidi(); };

    appliedLabel.setColour (juce::Label::textColourId, Theme::accentBoth);
    appliedLabel.setFont (juce::FontOptions (12.0f));

    for (auto* c : std::initializer_list<juce::Component*> { &useAllButton, &useKeyButton, &useBpmButton, &useRhythmButton, &anotherButton, &swapButton, &altButton,
                                                             &folderButton, &cancelButton, &closeButton, &drumsChip, &bassChip, &melodicChip, &appliedLabel,
                                                             &vocalsChip, &instChip, &stopStemsButton, &voiceMidiButton, &separateButton,
                                                             &layersButton, &partBox, &lengthBox, &partLabel, &layersStatus, &fullMidiChip })
        addChildComponent (c);

    closeButton.setVisible (true);
    updateVisibility();
}

SongPanel::~SongPanel()
{
    if (layersCancel) *layersCancel = true;
    stopTimer();
    fullMidiJob.reset();
    job.reset();
}

void SongPanel::updateVisibility()
{
    const bool busy = isBusy();
    const bool hasResult = ! busy && proc.lastAnalysis.ok;
    const auto& an0 = proc.lastAnalysis;
    const bool hasError = ! busy && ! proc.lastAnalysis.ok && proc.lastAnalysis.error.isNotEmpty();

    for (auto* c : std::initializer_list<juce::Component*> { &useAllButton, &useKeyButton, &useBpmButton, &useRhythmButton, &swapButton, &altButton,
                                                             &folderButton, &drumsChip, &bassChip, &melodicChip, &appliedLabel })
        c->setVisible (hasResult);
    vocalsChip.setVisible (hasResult && (an0.aiStems || ! an0.stemsReady));
    instChip.setVisible (hasResult && (an0.aiStems || ! an0.stemsReady));
    stopStemsButton.setVisible (hasResult && isSeparating());
    separateButton.setVisible (hasResult && ! isSeparating() && ! an0.stemsReady);
    separateButton.setButtonText (AiSeparator::isAvailable() ? "Separar pistas con IA" : "Separar pistas");
    voiceMidiButton.setVisible (hasResult && an0.stemsReady);
    voiceMidiButton.setButtonText (an0.aiStems ? "Solo la voz al piano roll" : "Melodia (sin IA) al piano roll");
    for (auto* c : std::initializer_list<juce::Component*> { &layersButton, &partBox, &lengthBox, &partLabel })
        c->setVisible (hasResult && an0.stemsReady);
    layersStatus.setVisible (hasResult && (an0.stemsReady || layersStatus.getText().isNotEmpty()));
    layersButton.setEnabled (! layersWorking);
    layersButton.setButtonText (layersWorking ? "Sacando las capas..." : "Todo en capas al piano roll");
    if (hasResult && an0.stemsReady && partBox.getNumItems() == 0) refreshPartBox();
    folderButton.setVisible (hasResult && an0.stemsReady);
    fullMidiChip.setVisible (hasResult && songFile.existsAsFile() && MidiTranscriber::isAvailable());
    anotherButton.setVisible (hasResult || hasError);
    cancelButton.setVisible (busy);
    vocalsChip.setFile (an0.vocals);
    instChip.setFile (an0.instrumental);

    drumsChip.setFile (proc.lastAnalysis.drums);
    bassChip.setFile (proc.lastAnalysis.bass);
    melodicChip.setFile (proc.lastAnalysis.melodic);
    {
        const auto& an = proc.lastAnalysis;
        const int rel = an.minor ? (an.root + 3) % 12 : (an.root + 9) % 12;
        swapButton.setButtonText ("Cambiar a " + SongAnalyzer::keyName (rel, ! an.minor));
        altButton.setButtonText ("O prueba " + SongAnalyzer::keyName (an.altRoot, an.altMinor));
    }
    resized();
}

void SongPanel::chooseFile()
{
    if (isBusy()) return;
    chooser = std::make_unique<juce::FileChooser> ("Escoge una cancion", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<SongPanel> (this)] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile())
                safe->startAnalysis (fc.getResult());
        });
}

void SongPanel::startAnalysis (const juce::File& f)
{
    if (isBusy()) return;
    job.reset(); // si estaba separando otra, la detenemos
    stemsMode = false;
    fullMidiJob.reset();
    fullMidiChip.setIdle();
    songFile = f;
    partBox.clear (juce::dontSendNotification);
    layersStatus.setText ({}, juce::dontSendNotification);
    analyzingName = f.getFileName();
    shownProgress = 0.0f;
    shownStemProgress = 0.0f;
    appliedLabel.setText ({}, juce::dontSendNotification);
    job = std::make_unique<SongAnalyzerJob> (f,
        [safe = juce::Component::SafePointer<SongPanel> (this)] (SongAnalysis r) { if (safe != nullptr) safe->finished (std::move (r)); },
        [safe = juce::Component::SafePointer<SongPanel> (this)] (SongAnalysis r) { if (safe != nullptr) safe->stemsFinished (std::move (r)); });
    job->startThread (juce::Thread::Priority::low);
    startTimerHz (12);
    updateVisibility();
    repaint();
}

void SongPanel::finished (SongAnalysis r)
{
    proc.lastAnalysis = std::move (r);
    job.reset();
    stopTimer();
    // la separación arranca sola (con poca fuerza para que FL siga sonando bien)
    if (proc.lastAnalysis.ok) { startStems(); return; }
    updateVisibility();
    repaint();
}

void SongPanel::refreshPartBox()
{
    const auto& an = proc.lastAnalysis;
    const int bars = lengthBox.getSelectedId() == 1 ? 4 : (lengthBox.getSelectedId() == 3 ? 16 : 8);
    const int total = SongLayers::totalBars (an);
    const double bs = 240.0 / juce::jmax (40.0, an.bpm);
    partBox.clear (juce::dontSendNotification);
    partBox.addItem ("La parte mas fuerte (auto)", 1);
    for (int b = 0, id = 2; b < total; b += 4, ++id)
    {
        const int sec = (int) (an.firstBeatSeconds + b * bs);
        partBox.addItem ("Compas " + juce::String (b + 1) + " a " + juce::String (juce::jmin (total, b + bars))
                         + "  (" + juce::String (sec / 60) + ":" + juce::String (sec % 60).paddedLeft ('0', 2) + ")", id);
    }
    partBox.setSelectedId (1, juce::dontSendNotification);
}

void SongPanel::startLayers (const juce::File& only)
{
    if (layersWorking || ! proc.lastAnalysis.stemsReady) return;
    LayerOptions opt;
    opt.bars = lengthBox.getSelectedId() == 1 ? 4 : (lengthBox.getSelectedId() == 3 ? 16 : 8);
    opt.startBar = partBox.getSelectedId() <= 1 ? -1 : (partBox.getSelectedId() - 2) * 4;
    opt.only = only;
    layersProgress = std::make_shared<std::atomic<float>> (0.0f);
    opt.progress = [value = layersProgress] (float p) { *value = p; };
    layersWorking = true;
    layersStatus.setText ("Escuchando para sacar melodia, acordes, bajo y arpegio...", juce::dontSendNotification);
    updateVisibility();
    startTimerHz (10);

    layersCancel = std::make_shared<std::atomic<bool>> (false);
    auto cancel = layersCancel;
    const auto analysis = proc.lastAnalysis;
    juce::Component::SafePointer<SongPanel> safe (this);
    juce::Thread::launch ([analysis, opt, cancel, safe]
    {
        auto r = SongLayers::transcribe (analysis, opt, [cancel] { return cancel->load(); });
        if (cancel->load()) return;
        juce::MessageManager::callAsync ([safe, r] { if (safe != nullptr) safe->layersFinished (r); });
    });
}

void SongPanel::layersFinished (LayerResult r)
{
    layersWorking = false;
    if (! r.ok)
    {
        layersStatus.setText (r.error, juce::dontSendNotification);
        updateVisibility();
        return;
    }
    // tonalidad y BPM de la canción, y las capas al piano roll
    proc.applySongKey (proc.lastAnalysis);
    proc.applySongBpm (proc.lastAnalysis);
    proc.stopPreview();   // que Play empiece desde el inicio
    proc.setPattern (r.pattern);
    for (int i = 0; i < Pattern::numLayers; ++i) proc.setLayerOn (i, true);
    layersStatus.setText ("Listo (compases " + juce::String (r.startBar + 1) + "-" + juce::String (r.startBar + r.pattern.lengthSteps / 16) + "). "
                          + r.summary + (r.usedEngine ? "\nEspacio = escuchar. Cada color es una capa: clic derecho para oir solo una."
                                                      : "\nAproximado: instala MonoBoy-Lab IA para detectar varias notas a la vez."),
                          juce::dontSendNotification);
    updateVisibility();
    if (onLayersPasted) onLayersPasted();
}

void SongPanel::stemsFinished (SongAnalysis r)
{
    auto& an = proc.lastAnalysis;
    an.drums = r.drums; an.bass = r.bass; an.melodic = r.melodic;
    an.vocals = r.vocals; an.instrumental = r.instrumental;
    an.aiStems = r.aiStems; an.stemsReady = r.stemsReady; an.stemsError = r.stemsError;
    partBox.clear (juce::dontSendNotification);
    layersStatus.setText ({}, juce::dontSendNotification);
    job.reset();
    stemsMode = false;
    updateVisibility();
    repaint();
}

void SongPanel::startStems()
{
    if (job != nullptr || ! proc.lastAnalysis.ok || ! songFile.existsAsFile()) return;
    shownStemProgress = 0.0f;
    job = std::make_unique<SongAnalyzerJob> (songFile, nullptr,
        [safe = juce::Component::SafePointer<SongPanel> (this)] (SongAnalysis r) { if (safe != nullptr) safe->stemsFinished (std::move (r)); });
    job->setStemsOnly (proc.lastAnalysis);
    stemsMode = true;
    job->startThread (juce::Thread::Priority::low);
    startTimerHz (10);
    updateVisibility();
    repaint();
}

void SongPanel::toggleFullMidi()
{
    if (fullMidiJob != nullptr)
    {
        fullMidiJob.reset();
        fullMidiChip.setIdle();
        layersStatus.setText ({}, juce::dontSendNotification);
        return;
    }
    if (! songFile.existsAsFile()) return;
    juce::Component::SafePointer<SongPanel> safe (this);
    fullMidiJob = std::make_unique<FullMidiJob> (songFile, [safe, song = songFile] (MidiTranscriber::Result r)
    {
        // si mientras tanto abriste otra canción o lo detuviste, este resultado ya no sirve
        if (safe != nullptr && safe->fullMidiJob != nullptr && safe->songFile == song) safe->fullMidiFinished (r);
    });
    fullMidiChip.setWorking (0.0f);
    layersStatus.setText ("Sacando el MIDI de toda la cancion. Tarda varios minutos; mientras puedes seguir usando FL Studio.", juce::dontSendNotification);
    layersStatus.setVisible (true);
    fullMidiJob->startThread (juce::Thread::Priority::low);
    startTimerHz (10);
}

void SongPanel::fullMidiFinished (const MidiTranscriber::Result& r)
{
    fullMidiJob.reset();
    fullMidiChip.setIdle();
    auto message = r.error;
    if (r.ok)
    {
        const auto& an = proc.lastAnalysis;
        const auto file = SongAnalyzer::stemsFolder().getChildFile (juce::File::createLegalFileName (an.songName).substring (0, 40) + " - MIDI completo.mid");
        if (MidiTranscriber::writeMidiFile (r, an.bpm, an.firstBeatSeconds, file))
        {
            fullMidiChip.setReady (file);
            juce::StringArray names;
            for (const auto& t : r.tracks) names.addIfNotAlreadyThere (t.name);
            message = "MIDI completo listo: " + juce::String ((int) r.notes.size()) + " notas (" + names.joinIntoString (", ") + ").";
        }
        else message = "No pude guardar el archivo MIDI.";
    }
    layersStatus.setText (message, juce::dontSendNotification);
    updateVisibility();
}

void SongPanel::timerCallback()
{
    if (job != nullptr)
    {
        shownProgress = job->progress.load();
        shownStemProgress = job->stemProgress.load();
        repaint();
    }
    if (fullMidiJob != nullptr) fullMidiChip.setWorking (fullMidiJob->progress.load());
    if (layersWorking && MidiTranscriber::isAvailable())
        layersStatus.setText ("Escuchando con IA para separar melodia, acordes, bajo y arpegio...  " + juce::String ((int) (layersProgress->load() * 100.0f)) + "%",
                              juce::dontSendNotification);
    if (job == nullptr && fullMidiJob == nullptr && ! layersWorking) stopTimer();
}

void SongPanel::mouseUp (const juce::MouseEvent& e)
{
    // clic en la zona grande (cuando no hay resultado) = buscar archivo
    if (! isBusy() && ! proc.lastAnalysis.ok && e.eventComponent == this)
        chooseFile();
}

void SongPanel::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (Theme::bg);
    g.fillRoundedRectangle (area, 14.0f);

    const auto& a = proc.lastAnalysis;
    const bool showResult = ! isBusy() && a.ok;
    const float W = area.getWidth(), H = area.getHeight();
    const float split = W * 0.5f;

    if (showResult)
    {
        // tarjeta izquierda (resultado) y dos tarjetas a la derecha
        Theme::drawNeonPanel (g, { 8.0f, 8.0f, split - 8.0f, H - 16.0f }, 14.0f);
        Theme::drawNeonPanel (g, { split + 34.0f, 50.0f, W - split - 44.0f, 88.0f }, 14.0f);
        Theme::drawNeonPanel (g, { split + 34.0f, 152.0f, W - split - 44.0f, H - 160.0f }, 14.0f);
    }
    else
        Theme::drawNeonPanel (g, area.reduced (8.0f), 14.0f);

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("Lector de canciones", 22, 14, 400, 26, juce::Justification::centredLeft);

    // ---- Analizando ----
    if (isBusy())
    {
        auto c = area.reduced (area.getWidth() * 0.2f, 0).withSizeKeepingCentre (area.getWidth() * 0.6f, 90.0f);
        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (15.0f));
        const juce::String stage = shownProgress < 0.4f ? "Escuchando las notas..." : shownProgress < 0.55f ? "Buscando el ritmo y el BPM..."
                                                                                                            : "Buscando el ritmo...";
        g.drawText (stage + "  " + juce::String ((int) (shownProgress * 100)) + "%", c.removeFromTop (30), juce::Justification::centred);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (analyzingName, c.removeFromTop (20), juce::Justification::centred);
        auto bar = c.removeFromTop (22).reduced (0, 4);
        Theme::drawPill (g, bar, 7.0f, false, false, false);
        auto fill = bar.withWidth (juce::jmax (14.0f, bar.getWidth() * shownProgress));
        Theme::drawGlow (g, fill.getTopRight().translated (0, 7), 30.0f, Theme::neon.withAlpha (0.3f));
        g.setGradientFill (juce::ColourGradient (Theme::neonDark, fill.getX(), 0, Theme::neon, fill.getRight(), 0, false));
        g.fillRoundedRectangle (fill.reduced (1.5f), 6.0f);
        return;
    }

    // ---- Sin canción todavía (o error) ----
    if (! a.ok)
    {
        auto drop = area.reduced (40.0f, 56.0f);
        Theme::drawGlass (g, drop, 18.0f, Theme::neon, 0.8f);
        const float dash[] = { 8.0f, 6.0f };
        juce::Path pth, dashed;
        pth.addRoundedRectangle (drop.reduced (6.0f), 14.0f);
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, pth, dash, 2);
        g.setColour (Theme::neon.withAlpha (0.6f));
        g.fillPath (dashed);

        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText ("Suelta aqui tu cancion (WAV o MP3)", drop.withTrimmedBottom (drop.getHeight() * 0.45f), juce::Justification::centredBottom);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("o haz clic para buscarla", drop.withTrimmedTop (drop.getHeight() * 0.55f).withHeight (24), juce::Justification::centredTop);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (AiSeparator::isAvailable() ? "Te digo la tonalidad, la escala y el BPM, copio su ritmo y la separo con IA en voz, bateria, bajo y melodia."
                                               : "Te digo la tonalidad, la escala y el BPM, copio su ritmo y la separo en bateria, bajo y melodia.",
                    drop.withTrimmedTop (drop.getHeight() * 0.55f + 30).withHeight (20), juce::Justification::centredTop);
        if (a.error.isNotEmpty())
        {
            g.setColour (Theme::noteOut);
            g.drawText (a.error, drop.withTrimmedTop (drop.getHeight() * 0.8f), juce::Justification::centred);
        }
        return;
    }

    // ---- Resultado ----
    const int x0 = 22;
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (a.songName + "  (" + juce::String ((int) a.lengthSeconds / 60) + ":" + juce::String ((int) a.lengthSeconds % 60).paddedLeft ('0', 2) + ")",
                x0, 40, 480, 18, juce::Justification::centredLeft);

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText (SongAnalyzer::keyName (a.root, a.minor), x0, 60, 330, 40, juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.setColour (Theme::neon);
    g.drawText (juce::String (a.bpm, a.bpm == std::round (a.bpm) ? 0 : 1) + " BPM", x0, 136, 200, 40, juce::Justification::centredLeft);

    const int rel = a.minor ? (a.root + 3) % 12 : (a.root + 9) % 12;
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (Theme::textDim);
    const juce::String sure = a.keyConfidence > 0.75f ? "bastante seguro" : a.keyConfidence > 0.45f ? "puede ser otra" : "no muy seguro, prueba las otras";
    g.drawText ("Escala: " + juce::String (a.minor ? "Menor natural" : "Mayor") + "  (" + sure + ")", x0, 100, 480, 20, juce::Justification::centredLeft);
    g.drawText ("Usa las mismas notas que " + SongAnalyzer::keyName (rel, ! a.minor) + ". Si no te suena, usa los botones de la derecha.",
                x0, 118, 480, 20, juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("(o " + juce::String (juce::roundToInt (a.bpm * 2)) + " / " + juce::String (juce::roundToInt (a.bpm / 2)) + " si la sientes al doble o a la mitad)",
                x0 + 150, 146, 330, 20, juce::Justification::centredLeft);

    // Notas más usadas (barras)
    const auto mask = Scales::mask (a.root, a.minor ? 1 : 0);
    const float bw = 34.0f, bh = 56.0f, by = 182.0f;
    g.setFont (juce::FontOptions (11.0f));
    for (int i = 0; i < 12; ++i)
    {
        const int pc = (a.root + i) % 12;
        float mn = 1.0f; for (float cv : a.chroma) mn = juce::jmin (mn, cv);
        const float v = (a.chroma[(size_t) pc] - mn) / juce::jmax (0.001f, 1.0f - mn);
        const float bx = (float) x0 + i * (bw + 4.0f);
        auto full = juce::Rectangle<float> (bx, by, bw, bh);
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        g.fillRoundedRectangle (full, 5.0f);
        const auto col = pc == a.root ? Theme::neon : (mask[(size_t) pc] ? Theme::accent1 : juce::Colour (0xff59605c));
        auto bar = full.withTop (by + bh * (1.0f - juce::jlimit (0.06f, 1.0f, v)));
        if (mask[(size_t) pc]) Theme::drawGlow (g, bar.getCentre(), bw * 0.8f, col.withAlpha (0.18f));
        Theme::drawPill (g, bar, 5.0f, true, false, false, col);
        g.setColour (mask[(size_t) pc] ? Theme::text : Theme::textDim);
        g.drawText (solfege[pc], (int) bx, (int) (by + bh + 2), (int) bw, 16, juce::Justification::centred);
    }
    g.setColour (Theme::textDim);
    g.drawText ("Notas que mas suenan en tu cancion (verde = tonica, azul = en la escala)", x0, (int) (by + bh + 18), 460, 16, juce::Justification::centredLeft);

    // Ritmo detectado
    const float ry = by + bh + 44.0f, cw = 20.0f;
    g.drawText ("Ritmo principal:", x0, (int) ry, 110, 22, juce::Justification::centredLeft);
    for (int i = 0; i < 16; ++i)
    {
        auto cell = juce::Rectangle<float> ((float) x0 + 112 + i * (cw + 3), ry, cw, cw);
        if (a.rhythm[(size_t) i])
        {
            const auto c = i % 4 == 0 ? Theme::neon : Theme::accent1;
            Theme::drawGlow (g, cell.getCentre(), cw, c.withAlpha (0.3f));
            g.setGradientFill (juce::ColourGradient (c.brighter (0.5f), cell.getX(), cell.getY(), c.darker (0.5f), cell.getX(), cell.getBottom(), false));
            g.fillEllipse (cell);
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.fillEllipse (cell.reduced (cw * 0.25f, cw * 0.12f).withHeight (cw * 0.3f));
        }
        else
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRoundedRectangle (cell, 4.0f);
        }
    }

    // ¿está instalado el lector de MIDI con IA?
    {
        const bool ready = MidiTranscriber::isAvailable();
        const int x = getWidth() / 2 + 46, y = 540;
        g.setColour (ready ? Theme::neon : Theme::noteOut);
        g.fillEllipse ((float) x, (float) y + 5.0f, 8.0f, 8.0f);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (ready ? "Lector de MIDI con IA: funcionando" : "Lector de MIDI con IA: no instalado. Instala MonoBoy-Lab-IA-Opcional para mejores MIDI.",
                    x + 14, y, getWidth() - x - 36, 18, juce::Justification::centredLeft);
    }

    // títulos de la derecha
    const int rx = getWidth() / 2 + 46;
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("Pasalo a tu plugin", rx, 56, 300, 20, juce::Justification::centredLeft);
    g.drawText ("Pistas separadas (arrastralas a FL)", rx, 160, 360, 20, juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (11.0f));
    const int sy = 316;
    if (isSeparating())
    {
        const bool ai = AiSeparator::isAvailable();
        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ((ai ? "Separando con IA (voz, bateria, bajo y melodia)...  " : "Separando bateria, bajo y melodia...  ")
                        + juce::String ((int) (shownStemProgress * 100)) + "%",
                    rx, sy, 440, 20, juce::Justification::centredLeft);
        auto bar = juce::Rectangle<float> ((float) rx, (float) sy + 24, (float) (getWidth() - rx - 130), 14.0f);
        Theme::drawPill (g, bar, 7.0f, false, false, false);
        auto fill = bar.withWidth (juce::jmax (14.0f, bar.getWidth() * shownStemProgress));
        g.setGradientFill (juce::ColourGradient (Theme::neonDark, fill.getX(), 0, Theme::neon, fill.getRight(), 0, false));
        g.fillRoundedRectangle (fill.reduced (1.5f), 6.0f);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (11.0f));
        if (ai) g.drawText ("La IA tarda unos 3 a 6 minutos (usa poca fuerza para que FL siga sonando bien).", rx, sy + 42, 460, 16, juce::Justification::centredLeft);
    }
    else if (! a.stemsReady)
    {
        g.setColour (Theme::textDim);
        g.drawText (AiSeparator::isAvailable() ? "Separa voz, instrumental, bateria, bajo y melodia. Tarda unos minutos."
                                               : "Separa bateria, bajo y melodia (basica). Para sacar la voz, instala el paquete opcional MonoBoy-Lab IA.",
                    rx, 356, getWidth() - rx - 24, 16, juce::Justification::centredLeft);
    }
    else if (a.stemsReady)
    {
        g.setColour (Theme::textDim);
        g.drawText (a.aiStems ? "Separado con IA (Demucs)." : "Separacion basica (sin IA): la voz queda junto con la melodia."
                                    + juce::String (a.stemsError.isNotEmpty() ? "  " + a.stemsError : juce::String()),
                    rx, sy - 6, 460, 16, juce::Justification::centredLeft);
    }
}

void SongPanel::resized()
{
    swapButton.setBounds (getWidth() / 2 - 186, 60, 170, 28);
    altButton.setBounds (getWidth() / 2 - 186, 92, 170, 28);
    cancelButton.setBounds (getWidth() / 2 - 60, getHeight() / 2 + 60, 120, 32);

    const int rx = getWidth() / 2 + 46, rw = getWidth() - rx - 22;
    closeButton.setBounds (getWidth() - 104, 8, 92, 34);
    useAllButton.setBounds (rx, 80, 140, 40);
    const int bw = (rw - 146) / 3;
    useKeyButton.setBounds (rx + 146, 80, bw - 4, 40);
    useBpmButton.setBounds (rx + 146 + bw, 80, bw - 4, 40);
    useRhythmButton.setBounds (rx + 146 + bw * 2, 80, bw - 4, 40);
    appliedLabel.setBounds (rx, 120, rw, 18);

    const int cw = (rw - 12) / 3;
    const bool twoRows = vocalsChip.isVisible();
    const int y1 = 184, y2 = twoRows ? 246 : 184;
    vocalsChip.setBounds (rx, y1, (rw - 6) / 2, 56);
    instChip.setBounds (rx + (rw - 6) / 2 + 6, y1, (rw - 6) / 2, 56);
    drumsChip.setBounds (rx, y2, cw, 56);
    bassChip.setBounds (rx + cw + 6, y2, cw, 56);
    melodicChip.setBounds (rx + (cw + 6) * 2, y2, cw, 56);
    stopStemsButton.setBounds (getWidth() - 120, 334, 96, 30);
    separateButton.setBounds (rx, 310, juce::jmin (rw, 260), 40);

    voiceMidiButton.setBounds (rx, 360, 210, 40);
    layersButton.setBounds (rx + 216, 360, rw - 216, 40);
    partLabel.setBounds (rx, 408, 46, 28);
    partBox.setBounds (rx + 46, 408, juce::jmax (160, rw - 46 - 130), 28);
    lengthBox.setBounds (rx + rw - 122, 408, 122, 28);
    layersStatus.setBounds (rx, 440, rw, 46);
    folderButton.setBounds (rx, 494, 130, 32);
    anotherButton.setBounds (rx + 140, 494, 130, 32);
    fullMidiChip.setBounds (rx + 280, 490, rw - 280, 40);
    if (! proc.lastAnalysis.ok) anotherButton.setBounds (getWidth() / 2 - 65, getHeight() - 46, 130, 32);
}
