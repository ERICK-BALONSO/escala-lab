#include "PluginEditor.h"
#include "Theme.h"
#include "Sounds.h"
#include "BinaryData.h"

namespace
{
    const char* solfege[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };

    void styleLabel (juce::Label& l, const juce::String& text, float size = 13.0f, juce::Colour c = Theme::textDim)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::FontOptions (size));
        l.setColour (juce::Label::textColourId, c);
    }

    void styleSlider (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setColour (juce::Slider::thumbColourId, Theme::neon);
    }
}

// ================= RhythmPad =================
int RhythmPad::cellAt (int x) const { return juce::jlimit (0, 15, x * 16 / juce::jmax (1, getWidth())); }

void RhythmPad::paint (juce::Graphics& g)
{
    const auto r = proc.getRhythm();
    const float cw = getWidth() / 16.0f;
    for (int i = 0; i < 16; ++i)
    {
        auto cell = juce::Rectangle<float> (i * cw, 0.0f, cw, (float) getHeight()).reduced (2.0f);
        const bool beat = i % 4 == 0;
        if (r[(size_t) i])
        {
            Theme::drawPill (g, cell, 4.0f, true, false, false);
        }
        else
            Theme::drawPill (g, cell, 4.0f, false, false, false);
        if (beat)
        {
            g.setColour (Theme::textDim);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (juce::String (i / 4 + 1), cell.reduced (3.0f), juce::Justification::topLeft);
        }
    }
}

void RhythmPad::mouseDown (const juce::MouseEvent& e)
{
    auto r = proc.getRhythm();
    lastCell = cellAt (e.x);
    paintValue = ! r[(size_t) lastCell];
    r[(size_t) lastCell] = paintValue;
    proc.setRhythm (r);
    repaint();
}

void RhythmPad::mouseDrag (const juce::MouseEvent& e)
{
    const int c = cellAt (e.x);
    if (c == lastCell) return;
    lastCell = c;
    auto r = proc.getRhythm();
    r[(size_t) c] = paintValue;
    proc.setRhythm (r);
    repaint();
}

// ================= DragZone =================
void DragZone::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    Theme::drawPill (g, r, r.getHeight() * 0.45f, false, hover, dragging);
    Theme::drawNeonRim (g, r, r.getHeight() * 0.45f, Theme::neon, hover ? 0.9f : 0.6f);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (juce::String::fromUTF8 ("\xe2\x86\x97  Arrastra desde aqui a FL Studio (MIDI)"), getLocalBounds(), juce::Justification::centred);
}

void DragZone::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6) return;
    const auto file = proc.exportMidiToTempFile();
    if (! file.existsAsFile()) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                [safe = juce::Component::SafePointer<DragZone> (this)]
                                                                { if (safe) { safe->dragging = false; safe->repaint(); } });
}

// ================= Editor =================
EscalaLabEditor::EscalaLabEditor (EscalaLabProcessor& p)
    : AudioProcessorEditor (&p), proc (p), rhythmPad (p), roll (p), dragZone (p)
{
    setLookAndFeel (&glassLnf);
    logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
    // ---- Escalas ----
    styleLabel (rootLabel, "Nota base (tonica)");
    styleLabel (scale1Label, "Escala 1  (azul)", 13.0f, Theme::accent1);
    styleLabel (scale2Label, "Escala 2  (naranja, opcional)", 13.0f, Theme::accent2);
    styleLabel (notesLabel, "", 14.0f, Theme::text);
    styleLabel (feeling1, "", 12.0f);
    styleLabel (feeling2, "", 12.0f);

    for (int i = 0; i < 12; ++i) rootBox.addItem (Scales::noteName (i), i + 1);
    scale2Box.addItem ("Ninguna", 1);
    for (int i = 0; i < (int) Scales::all().size(); ++i)
    {
        scale1Box.addItem (Scales::all()[(size_t) i].name, i + 1);
        scale2Box.addItem (Scales::all()[(size_t) i].name, i + 2);
    }
    rootAtt   = std::make_unique<ComboAttach> (proc.params, "root", rootBox);
    scale1Att = std::make_unique<ComboAttach> (proc.params, "scale1", scale1Box);
    scale2Att = std::make_unique<ComboAttach> (proc.params, "scale2", scale2Box);

    for (auto* c : { &rootLabel, &scale1Label, &scale2Label, &notesLabel, &feeling1, &feeling2 }) addAndMakeVisible (c);
    for (auto* c : { &rootBox, &scale1Box, &scale2Box }) addAndMakeVisible (c);

    // ---- Generador ----

    generateButton.onClick = [this] { proc.generateVariations(); };
    addAndMakeVisible (generateButton);

    for (int i = 0; i < EscalaLabProcessor::numVariations; ++i)
    {
        auto& b = variationButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setTooltip ("Variacion " + juce::String (i + 1));
        b.setClickingTogglesState (false);
        b.setColour (juce::TextButton::buttonOnColourId, Theme::neon);
        b.onClick = [this, i] { proc.selectVariation (i); };
        addAndMakeVisible (b);
    }

    playButton.setClickingTogglesState (true);
    playButton.setColour (juce::TextButton::buttonOnColourId, Theme::playhead);
    playButton.onClick = [this] { proc.setPreviewing (playButton.getToggleState()); };

    // ---- Estilo, BPM ----
    styleLabel (styleNameLabel, "Estilo");
    styleBox.setTooltip ("Estilo de la melodia. 'Sorpresa' hace cada variacion de un estilo distinto.");
    styleBox.addItemList (Styles::names(), 1);
    styleAtt = std::make_unique<ComboAttach> (proc.params, "style", styleBox);
    addAndMakeVisible (styleBox);
    addAndMakeVisible (styleNameLabel);

    styleLabel (bpmLabel, "BPM");
    styleLabel (descLabel, "", 12.0f, Theme::accentBoth);
    bpmSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 22);
    bpmSlider.setColour (juce::Slider::thumbColourId, Theme::playhead);
    bpmAtt = std::make_unique<SliderAttach> (proc.params, "bpm", bpmSlider);
    followHostAtt = std::make_unique<ButtonAttach> (proc.params, "followHost", followHostToggle);
    followHostToggle.setColour (juce::ToggleButton::textColourId, Theme::text);
    followHostToggle.setColour (juce::ToggleButton::tickColourId, Theme::playhead);
    followHostToggle.setTooltip ("Encendido: usa el tempo de tu proyecto de FL. Apagado: usa el BPM de aqui.");
    for (auto* c : std::initializer_list<juce::Component*> { &bpmLabel, &bpmSlider, &followHostToggle, &descLabel }) addAndMakeVisible (c);
    clearButton.onClick = [this] { proc.clearPattern(); };
    saveButton.onClick = [this] { saveMidi(); };
    for (auto* b : { &playButton, &clearButton, &saveButton }) addAndMakeVisible (b);

    styleLabel (barsLabel, "Compases");
    styleLabel (octaveLabel, "Octava");
    styleLabel (densityLabel, "Notas: pocas / muchas");
    styleLabel (jumpsLabel, "Saltos: suaves / grandes");
    styleLabel (volumeLabel, "Volumen");
    barsBox.addItemList ({ "1", "2", "4", "8" }, 1);
    barsAtt = std::make_unique<ComboAttach> (proc.params, "bars", barsBox);

    for (auto* s : { &octaveSlider, &densitySlider, &jumpsSlider, &volumeSlider }) { styleSlider (*s); addAndMakeVisible (s); }
    octaveSlider.setTextBoxStyle (juce::Slider::TextBoxRight, true, 28, 20);
    octaveAtt  = std::make_unique<SliderAttach> (proc.params, "octave", octaveSlider);
    densityAtt = std::make_unique<SliderAttach> (proc.params, "density", densitySlider);
    jumpsAtt   = std::make_unique<SliderAttach> (proc.params, "jumps", jumpsSlider);
    volumeAtt  = std::make_unique<SliderAttach> (proc.params, "volume", volumeSlider);
    for (auto* c : { &barsLabel, &octaveLabel, &densityLabel, &jumpsLabel, &volumeLabel }) addAndMakeVisible (c);
    addAndMakeVisible (barsBox);

    // ---- Ritmo ----
    styleLabel (rhythmLabel, "Tu ritmo de ejemplo (1 compas, haz clic en los cuadros):", 13.0f, Theme::text);
    useRhythmAtt = std::make_unique<ButtonAttach> (proc.params, "useRhythm", useRhythmToggle);
    useRhythmToggle.setColour (juce::ToggleButton::textColourId, Theme::text);
    useRhythmToggle.setColour (juce::ToggleButton::tickColourId, Theme::accentBoth);
    for (auto* c : std::initializer_list<juce::Component*> { &rhythmLabel, &useRhythmToggle, &rhythmPad }) addAndMakeVisible (c);

    // ---- Piano roll ----
    roll.onPreviewNote = [this] (int pitch) { previewNote (pitch); };
    rollViewport.setViewedComponent (&roll, false);
    rollViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (rollViewport);

    addAndMakeVisible (dragZone);
    styleLabel (tipLabel, "Enter = play/pausa  |  teclas 1-8 = variaciones  |  Clic = poner nota  |  arrastrar = mover  |  borde derecho = alargar  |  clic derecho o doble clic = borrar  |  clic en el teclado = escuchar nota", 12.0f);
    addAndMakeVisible (tipLabel);

    setResizable (true, true);
    setResizeLimits (1040, 620, 2200, 1400);
    setSize (1100, 720);

    // Empieza mostrando la zona de la tónica
    rollViewport.setViewPosition (0, roll.yForPitch ((proc.params.getRawParameterValue ("octave")->load() + 2) * 12) - 120);

    // ---- Lector de canciones ----
    songButton.setColour (juce::TextButton::buttonColourId, Theme::accent1);

    songButton.setTooltip ("Sube una cancion: te digo tonalidad, escala y BPM, y la separo en pistas");
    songButton.onClick = [this] { showSongPanel (! songPanel.isVisible()); };
    songPanel.onClose = [this] { showSongPanel (false); };
    addAndMakeVisible (songButton);

    // ---- Sonido para escuchar ----
    soundBox.addItemList (Sounds::names(), 1);
    soundBox.setTooltip ("Sonido para escuchar la melodia (el MIDI que exportas no cambia)");
    soundAtt = std::make_unique<ComboAttach> (proc.params, "sound", soundBox);
    soundBox.onChange = [this] { previewNote (60 + proc.getRoot()); };
    addAndMakeVisible (soundBox);
    addChildComponent (songPanel);

    // Que ningún botón se quede con el teclado: así Enter siempre llega al plugin.
    std::function<void (juce::Component&)> noFocus = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            child->setWantsKeyboardFocus (false);
            child->setMouseClickGrabsKeyboardFocus (false);
            noFocus (*child);
        }
    };
    noFocus (*this);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);

    updateScaleInfo();
    startTimerHz (30);
}

EscalaLabEditor::~EscalaLabEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void EscalaLabEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);

    // Luces de color detras del vidrio
    const float W = (float) getWidth(), H = (float) getHeight();
    Theme::drawGlow (g, { W * 0.5f, 160.0f }, W * 0.45f, Theme::neon.withAlpha (0.035f));

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    if (logo.isValid())
    {
        // logo con un brillo verde suave detrás
        Theme::drawGlow (g, { 34.0f, 25.0f }, 30.0f, Theme::neon.withAlpha (0.12f));
        g.drawImageWithin (logo, 12, 3, 46, 42, juce::RectanglePlacement::centred);
    }
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText ("MonoBoy-Lab", logo.isValid() ? 64 : 16, 8, 200, 30, juce::Justification::centredLeft);

    // Paneles de fondo
    Theme::drawNeonPanel (g, { 12.0f, 48.0f, W - 24.0f, 90.0f }, 14.0f);
    {
        // panel del generador: vidrio oscuro sin borde fuerte (como tu ejemplo)
        juce::Rectangle<float> gen { 12.0f, 146.0f, W - 24.0f, 104.0f };
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0f1311), gen.getX(), gen.getY(), juce::Colour (0xff070908), gen.getX(), gen.getBottom(), false));
        g.fillRoundedRectangle (gen, 14.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (gen, 14.0f, 1.0f);
    }
    Theme::drawNeonPanel (g, { 9.0f, 283.0f, W - 18.0f, H - 283.0f - 63.0f }, 12.0f);

    // Leyenda de colores
    auto legend = [&] (int x, juce::Colour c, const juce::String& t)
    {
        Theme::drawGlow (g, { x + 6.0f, 269.0f }, 9.0f, c.withAlpha (0.35f));
        g.setColour (c);
        g.fillEllipse ((float) x + 1.0f, 264.0f, 10.0f, 10.0f);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (t, x + 16, 258, 160, 22, juce::Justification::centredLeft);
        return x + 16 + juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.0f)), t) + 18;
    };
    int x = 16;
    x = legend (x, Theme::accentRoot, "Tonica (nota casa)");
    x = legend (x, Theme::accent1, "Escala 1");
    x = legend (x, Theme::accent2, "Escala 2");
    x = legend (x, Theme::accentBoth, "En las dos escalas");
    legend (x, Theme::noteOut, "Nota fuera de la escala");
}

void EscalaLabEditor::resized()
{
    const int w = getWidth();

    bpmLabel.setBounds (w - 572, 10, 34, 24);
    bpmSlider.setBounds (w - 538, 10, 130, 24);
    followHostToggle.setBounds (w - 402, 10, 112, 24);
    volumeLabel.setBounds (w - 260, 10, 60, 24);
    volumeSlider.setBounds (w - 200, 10, 180, 24);

    // Fila de escalas
    const int col = (w - 40) / 4;
    rootLabel.setBounds (20, 52, col, 20);
    rootBox.setBounds (20, 74, col - 20, 26);
    scale1Label.setBounds (20 + col, 52, col, 20);
    scale1Box.setBounds (20 + col, 74, col - 20, 26);
    feeling1.setBounds (20 + col, 104, col - 10, 18);
    scale2Label.setBounds (20 + col * 2, 52, col, 20);
    scale2Box.setBounds (20 + col * 2, 74, col - 20, 26);
    feeling2.setBounds (20 + col * 2, 104, col - 10, 18);
    notesLabel.setBounds (20 + col * 3, 52, col - 10, 76);

    // Fila del generador
    generateButton.setBounds (20, 152, 160, 40);
    
    styleBox.setBounds (190, 160, 170, 28);
    int vx = 372;
    for (auto& b : variationButtons) { b.setBounds (vx, 152, 42, 40); vx += 45; }
    playButton.setBounds (vx + 10, 152, 120, 40);
    clearButton.setBounds (vx + 136, 152, 76, 40);
    descLabel.setBounds (w - 470, 258, 456, 22);
    descLabel.setJustificationType (juce::Justification::centredRight);

    int px = 20;
    barsLabel.setBounds (px, 200, 70, 18);        barsBox.setBounds (px, 220, 70, 24);       px += 90;
    octaveLabel.setBounds (px, 200, 120, 18);     octaveSlider.setBounds (px, 220, 130, 24); px += 150;
    densityLabel.setBounds (px, 200, 170, 18);    densitySlider.setBounds (px, 220, 160, 24); px += 180;
    jumpsLabel.setBounds (px, 200, 170, 18);      jumpsSlider.setBounds (px, 220, 160, 24);  px += 180;

    // Ritmo
    rhythmLabel.setBounds (px, 196, w - px - 150, 20);
    useRhythmToggle.setBounds (w - 150, 196, 130, 20);
    rhythmPad.setBounds (px, 218, w - px - 20, 30);

    // Piano roll
    const int bottom = 64;
    rollViewport.setBounds (12, 286, w - 24, getHeight() - 292 - bottom);
    roll.setSize (rollViewport.getMaximumVisibleWidth(), roll.getTotalHeight());

    dragZone.setBounds (10, getHeight() - bottom + 6, w - 160, 36);
    saveButton.setBounds (w - 142, getHeight() - bottom + 6, 132, 36);
    tipLabel.setBounds (10, getHeight() - 20, w - 20, 18);

    songButton.setBounds (204, 9, 140, 30);
    soundBox.setBounds (350, 10, 172, 28);
    songPanel.setBounds (6, 252, w - 12, getHeight() - 252 - 58);
}

void EscalaLabEditor::showSongPanel (bool show)
{
    songPanel.setVisible (show);
    songButton.setButtonText (show ? "Volver al piano roll" : "Analizar cancion");
    if (show) songPanel.toFront (false);
}

bool EscalaLabEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg"))
            return true;
    return false;
}

void EscalaLabEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg"))
        {
            showSongPanel (true);
            songPanel.startAnalysis (juce::File (f));
            return;
        }
}

void EscalaLabEditor::updateScaleInfo()
{
    const int root = proc.getRoot();
    const auto mask = proc.getCombinedMask();
    juce::StringArray names;
    for (int i = 0; i < 12; ++i)
        if (mask[(size_t) ((root + i) % 12)]) names.add (solfege[(root + i) % 12]);
    notesLabel.setText ("Notas que puedes usar:\n" + names.joinIntoString ("  "), juce::dontSendNotification);

    feeling1.setText (Scales::all()[(size_t) proc.getScale1()].feeling, juce::dontSendNotification);
    const int s2 = proc.getScale2();
    feeling2.setText (s2 >= 0 ? Scales::all()[(size_t) s2].feeling : "", juce::dontSendNotification);
}

void EscalaLabEditor::updateVariationButtons()
{
    for (int i = 0; i < EscalaLabProcessor::numVariations; ++i)
        variationButtons[(size_t) i].setToggleState (i == proc.getSelectedVariation(), juce::dontSendNotification);
}

void EscalaLabEditor::timerCallback()
{
    const int v = proc.patternVersion.load();
    if (v != lastPatternVersion)
    {
        lastPatternVersion = v;
        roll.refreshFromProcessor();
        rhythmPad.repaint();
        updateVariationButtons();
    }

    const auto m1 = proc.getScaleMask1(), m2 = proc.getScaleMask2();
    if (m1 != lastMask1 || m2 != lastMask2 || proc.getRoot() != lastRoot)
    {
        lastMask1 = m1; lastMask2 = m2; lastRoot = proc.getRoot();
        updateScaleInfo();
        roll.repaint();
    }

    roll.setPlayhead (proc.getPlayheadSteps());
    {
        const auto d = proc.getPattern().description;
        const auto text = d.isEmpty() ? juce::String() : "Variacion " + juce::String (proc.getSelectedVariation() + 1) + ":  " + d;
        if (descLabel.getText() != text) descLabel.setText (text, juce::dontSendNotification);
        const juce::String playText = proc.isPreviewing() ? "Pausa (Enter)" : "Play (Enter)";
        if (playButton.getButtonText() != playText) playButton.setButtonText (playText);
        const bool follow = proc.params.getRawParameterValue ("followHost")->load() > 0.5f;
        bpmSlider.setEnabled (! follow);
        bpmSlider.setAlpha (follow ? 0.45f : 1.0f);
    }
    if (playButton.getToggleState() != proc.isPreviewing())
        playButton.setToggleState (proc.isPreviewing(), juce::dontSendNotification);
}

// Enter = reproducir / pausar (cuando el plugin tiene el foco)
bool EscalaLabEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::returnKey)
    {
        proc.togglePreview();
        return true;
    }
    if (key.getKeyCode() >= '1' && key.getKeyCode() <= '8')
    {
        proc.selectVariation (key.getKeyCode() - '1');
        return true;
    }
    return false;
}

void EscalaLabEditor::mouseDown (const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void EscalaLabEditor::parentHierarchyChanged()
{
    if (isShowing()) grabKeyboardFocus();
}

void EscalaLabEditor::previewNote (int pitch)
{
    proc.keyboardState.noteOn (1, pitch, 0.8f);
    auto* p = &proc;
    juce::Timer::callAfterDelay (300, [p, pitch] { p->keyboardState.noteOff (1, pitch, 0.0f); });
}

void EscalaLabEditor::saveMidi()
{
    const auto temp = proc.exportMidiToTempFile();
    if (! temp.existsAsFile()) return;

    chooser = std::make_unique<juce::FileChooser> ("Guardar melodia MIDI",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (temp.getFileName()), "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [temp] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f != juce::File()) temp.copyFileTo (f.withFileExtension ("mid"));
                          });
}
