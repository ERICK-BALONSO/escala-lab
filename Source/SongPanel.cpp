#include "SongPanel.h"
#include "Theme.h"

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
    Theme::drawGlass (g, r, 12.0f, ready ? colour : juce::Colours::white, ready ? (hover ? 3.0f : 2.0f) : 0.6f);

    g.setColour (ready ? Theme::text : Theme::textDim);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (name, r.reduced (10, 4).withTrimmedBottom (r.getHeight() * 0.4f), juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (ready ? juce::String::fromUTF8 ("\xe2\x86\x97 arrastrala a FL") : "...", r.reduced (10, 4).withTrimmedTop (r.getHeight() * 0.5f),
                juce::Justification::centredLeft);
}

void StemChip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! file.existsAsFile() || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
        [safe = juce::Component::SafePointer<StemChip> (this)] { if (safe) safe->dragging = false; });
}

// ================= SongPanel =================
SongPanel::SongPanel (EscalaLabProcessor& p) : proc (p)
{
    useAllButton.setColour (juce::TextButton::buttonColourId, Theme::accentRoot);
    useAllButton.getProperties().set ("glassTint", true);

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
    folderButton.onClick = [this] { if (proc.lastAnalysis.drums.existsAsFile()) proc.lastAnalysis.drums.revealToUser(); };
    cancelButton.onClick = [this] { job.reset(); updateVisibility(); repaint(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    appliedLabel.setColour (juce::Label::textColourId, Theme::accentBoth);
    appliedLabel.setFont (juce::FontOptions (12.0f));

    for (auto* c : std::initializer_list<juce::Component*> { &useAllButton, &useKeyButton, &useBpmButton, &useRhythmButton, &anotherButton, &swapButton,
                                                             &folderButton, &cancelButton, &closeButton, &drumsChip, &bassChip, &melodicChip, &appliedLabel })
        addChildComponent (c);

    closeButton.setVisible (true);
    updateVisibility();
}

SongPanel::~SongPanel()
{
    stopTimer();
    job.reset();
}

void SongPanel::updateVisibility()
{
    const bool busy = job != nullptr;
    const bool hasResult = ! busy && proc.lastAnalysis.ok;
    const bool hasError = ! busy && ! proc.lastAnalysis.ok && proc.lastAnalysis.error.isNotEmpty();

    for (auto* c : std::initializer_list<juce::Component*> { &useAllButton, &useKeyButton, &useBpmButton, &useRhythmButton, &swapButton,
                                                             &folderButton, &drumsChip, &bassChip, &melodicChip, &appliedLabel })
        c->setVisible (hasResult);
    anotherButton.setVisible (hasResult || hasError);
    cancelButton.setVisible (busy);

    drumsChip.setFile (proc.lastAnalysis.drums);
    bassChip.setFile (proc.lastAnalysis.bass);
    melodicChip.setFile (proc.lastAnalysis.melodic);
    {
        const auto& an = proc.lastAnalysis;
        const int rel = an.minor ? (an.root + 3) % 12 : (an.root + 9) % 12;
        swapButton.setButtonText ("Cambiar a " + SongAnalyzer::keyName (rel, ! an.minor));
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
    analyzingName = f.getFileName();
    shownProgress = 0.0f;
    appliedLabel.setText ({}, juce::dontSendNotification);
    job = std::make_unique<SongAnalyzerJob> (f, [safe = juce::Component::SafePointer<SongPanel> (this)] (SongAnalysis r)
    {
        if (safe != nullptr) safe->finished (std::move (r));
    });
    job->startThread (juce::Thread::Priority::low);
    startTimerHz (20);
    updateVisibility();
    repaint();
}

void SongPanel::finished (SongAnalysis r)
{
    job.reset();
    stopTimer();
    proc.lastAnalysis = std::move (r);
    updateVisibility();
    repaint();
}

void SongPanel::timerCallback()
{
    if (job != nullptr)
    {
        shownProgress = job->progress.load();
        repaint();
    }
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
    g.setColour (Theme::bg.withAlpha (0.92f));
    g.fillRoundedRectangle (area, 14.0f);
    Theme::drawGlow (g, { area.getWidth() * 0.25f, area.getHeight() * 0.4f }, area.getWidth() * 0.35f, Theme::accentRoot.withAlpha (0.10f));
    Theme::drawGlow (g, { area.getWidth() * 0.8f, area.getHeight() * 0.7f }, area.getWidth() * 0.3f, Theme::accent1.withAlpha (0.08f));
    Theme::drawGlass (g, area, 14.0f, juce::Colours::white, 0.9f);

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("Lector de canciones", 20, 12, 400, 26, juce::Justification::centredLeft);

    const auto& a = proc.lastAnalysis;

    // ---- Analizando ----
    if (isBusy())
    {
        auto c = area.reduced (area.getWidth() * 0.2f, 0).withSizeKeepingCentre (area.getWidth() * 0.6f, 90.0f);
        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (15.0f));
        const juce::String stage = shownProgress < 0.4f ? "Escuchando las notas..." : shownProgress < 0.55f ? "Buscando el ritmo y el BPM..."
                                                                                                            : "Separando bateria, bajo y melodia...";
        g.drawText (stage + "  " + juce::String ((int) (shownProgress * 100)) + "%", c.removeFromTop (30), juce::Justification::centred);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (analyzingName, c.removeFromTop (20), juce::Justification::centred);
        auto bar = c.removeFromTop (22).reduced (0, 4);
        Theme::drawGlass (g, bar, 7.0f);
        auto fill = bar.withWidth (juce::jmax (14.0f, bar.getWidth() * shownProgress));
        Theme::drawGlow (g, fill.getTopRight().translated (0, 7), 30.0f, Theme::accentRoot.withAlpha (0.3f));
        g.setGradientFill (juce::ColourGradient (Theme::accent1, fill.getX(), 0, Theme::accentRoot, fill.getRight(), 0, false));
        g.fillRoundedRectangle (fill.reduced (1.5f), 6.0f);
        return;
    }

    // ---- Sin canción todavía (o error) ----
    if (! a.ok)
    {
        auto drop = area.reduced (40.0f, 56.0f);
        Theme::drawGlass (g, drop, 18.0f, Theme::accentRoot, 1.4f);
        const float dash[] = { 8.0f, 6.0f };
        juce::Path pth, dashed;
        pth.addRoundedRectangle (drop.reduced (6.0f), 14.0f);
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, pth, dash, 2);
        g.setColour (Theme::accentRoot.withAlpha (0.6f));
        g.fillPath (dashed);

        g.setColour (Theme::text);
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText ("Suelta aqui tu cancion (WAV o MP3)", drop.withTrimmedBottom (drop.getHeight() * 0.45f), juce::Justification::centredBottom);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("o haz clic para buscarla", drop.withTrimmedTop (drop.getHeight() * 0.55f).withHeight (24), juce::Justification::centredTop);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Te digo la tonalidad, la escala y el BPM, copio su ritmo y la separo en bateria, bajo y melodia.",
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
    g.setColour (Theme::playhead);
    g.drawText (juce::String (a.bpm, a.bpm == std::round (a.bpm) ? 0 : 1) + " BPM", x0, 136, 200, 40, juce::Justification::centredLeft);

    const int rel = a.minor ? (a.root + 3) % 12 : (a.root + 9) % 12;
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (Theme::textDim);
    const juce::String sure = a.keyConfidence > 0.7f ? "muy seguro" : a.keyConfidence > 0.4f ? "bastante seguro" : "no muy seguro, prueba la otra opcion";
    g.drawText ("Escala: " + juce::String (a.minor ? "Menor natural" : "Mayor") + "  (" + sure + ")", x0, 100, 480, 20, juce::Justification::centredLeft);
    g.drawText ("Usa las mismas notas que " + SongAnalyzer::keyName (rel, ! a.minor) + ". Si la sientes mas asi, cambiala:",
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
        const auto col = pc == a.root ? Theme::accentRoot : (mask[(size_t) pc] ? Theme::accent1 : Theme::noteOut.withAlpha (0.5f));
        auto bar = full.withTop (by + bh * (1.0f - juce::jlimit (0.05f, 1.0f, v)));
        g.setGradientFill (juce::ColourGradient (col.brighter (0.3f), bar.getX(), bar.getY(), col.darker (0.4f), bar.getX(), bar.getBottom(), false));
        g.fillRoundedRectangle (bar, 5.0f);
        g.setColour (mask[(size_t) pc] ? Theme::text : Theme::textDim);
        g.drawText (solfege[pc], (int) bx, (int) (by + bh + 2), (int) bw, 16, juce::Justification::centred);
    }
    g.setColour (Theme::textDim);
    g.drawText ("Notas que mas suenan en tu cancion (azul = en la escala)", x0, (int) (by + bh + 18), 460, 16, juce::Justification::centredLeft);

    // Ritmo detectado
    const float ry = by + bh + 44.0f, cw = 20.0f;
    g.drawText ("Ritmo principal:", x0, (int) ry, 110, 22, juce::Justification::centredLeft);
    for (int i = 0; i < 16; ++i)
    {
        auto cell = juce::Rectangle<float> ((float) x0 + 112 + i * (cw + 3), ry, cw, 22.0f);
        if (a.rhythm[(size_t) i]) Theme::drawGlass (g, cell, 5.0f, Theme::accentBoth, 5.0f);
        else Theme::drawGlass (g, cell, 5.0f, juce::Colours::white, i % 4 == 0 ? 1.3f : 0.7f);
    }

    // títulos de la derecha
    const int rx = getWidth() / 2 + 40;
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("Pasalo a tu plugin", rx, 44, 300, 20, juce::Justification::centredLeft);
    g.drawText ("Pistas separadas (arrastralas a FL)", rx, 160, 360, 20, juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Separacion basica (sin IA): la voz queda junto con la melodia.", rx, 246, 420, 16, juce::Justification::centredLeft);
}

void SongPanel::resized()
{
    closeButton.setBounds (getWidth() - 100, 10, 86, 30);
    swapButton.setBounds (22 + 330, 66, 150, 30);
    cancelButton.setBounds (getWidth() / 2 - 60, getHeight() / 2 + 60, 120, 32);

    const int rx = getWidth() / 2 + 40, rw = getWidth() - rx - 20;
    useAllButton.setBounds (rx, 68, 140, 38);
    const int bw = (rw - 150) / 3;
    useKeyButton.setBounds (rx + 150, 68, bw - 6, 38);
    useBpmButton.setBounds (rx + 150 + bw, 68, bw - 6, 38);
    useRhythmButton.setBounds (rx + 150 + bw * 2, 68, bw - 6, 38);
    appliedLabel.setBounds (rx, 110, rw, 20);

    const int cw = (rw - 12) / 3;
    drumsChip.setBounds (rx, 184, cw, 56);
    bassChip.setBounds (rx + cw + 6, 184, cw, 56);
    melodicChip.setBounds (rx + (cw + 6) * 2, 184, cw, 56);

    folderButton.setBounds (rx, 270, 130, 32);
    anotherButton.setBounds (rx + 140, 270, 130, 32);
    if (! proc.lastAnalysis.ok) anotherButton.setBounds (getWidth() / 2 - 65, getHeight() - 46, 130, 32);
}
