#include "PluginEditor.h"

#ifdef JucePlugin_VersionString
 #define MONOBOY_VERSION JucePlugin_VersionString
#else
 #define MONOBOY_VERSION "dev"
#endif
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

// ================= LayerButton =================
void LayerButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const bool on = proc.isLayerOn (layer);
    const auto c = Theme::layer (layer);
    const bool empty = count == 0;
    Theme::drawPill (g, r, r.getHeight() * 0.45f, false, hover && ! empty, dragging);
    if (on && ! empty) Theme::drawNeonRim (g, r, r.getHeight() * 0.45f, c, hover ? 0.95f : 0.65f);
    g.setColour (c.withAlpha (on && ! empty ? 1.0f : 0.3f));
    g.fillEllipse (r.getX() + 10.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f);
    g.setColour (empty ? Theme::textDim.withAlpha (0.5f) : (on ? Theme::text : Theme::textDim));
    g.setFont (juce::FontOptions (13.0f, on ? juce::Font::bold : juce::Font::plain));
    g.drawText (juce::String (Pattern::layerName (layer)) + (on ? "" : " (off)"),
                r.withTrimmedLeft (24.0f).toNearestInt(), juce::Justification::centred);
}

void LayerButton::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || count == 0) return;
    moved = true;
    const auto file = proc.exportMidiToTempFile (layer + 1);
    if (! file.existsAsFile()) return;
    dragging = true;
    FileDrag::start (file, this, [safe = juce::Component::SafePointer<LayerButton> (this)] (bool dropped)
    {
        if (! safe) return;
        safe->dragging = false;
        safe->repaint();
        if (! dropped && safe->onRejected) safe->onRejected (safe->layer + 1);
    });
}

void LayerButton::mouseUp (const juce::MouseEvent& e)
{
    dragging = false;
    if (moved || ! getLocalBounds().contains (e.getPosition())) { repaint(); return; }
    if (e.mods.isPopupMenu())
    {
        // solo esta capa
        for (int i = 0; i < Pattern::numLayers; ++i) proc.setLayerOn (i, i == layer);
    }
    else proc.setLayerOn (layer, ! proc.isLayerOn (layer));
    if (auto* parent = getParentComponent()) parent->repaint();
}

// ================= DragZone =================
void DragZone::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const bool hasContent = what != 2 || ! proc.getPlaybackPattern().chords.empty();
    Theme::drawPill (g, r, r.getHeight() * 0.45f, false, hover && hasContent, dragging);
    if (what == 0) Theme::drawNeonRim (g, r, r.getHeight() * 0.45f, Theme::neon, hover ? 0.9f : 0.6f);
    g.setColour (hasContent ? Theme::text : Theme::textDim);
    g.setFont (juce::FontOptions (what == 0 ? 15.0f : 12.5f, juce::Font::bold));
    g.drawText (title, getLocalBounds(), juce::Justification::centred);
}

void DragZone::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6) return;
    const auto file = proc.exportMidiToTempFile (what, true);   // en una sola pista, para que FL no pregunte cuál
    if (! file.existsAsFile()) return;
    dragging = true;
    moved = true;
    FileDrag::start (file, this, [safe = juce::Component::SafePointer<DragZone> (this)] (bool dropped)
    {
        if (! safe) return;
        safe->dragging = false;
        safe->repaint();
        if (! dropped && safe->onRejected) safe->onRejected();
    });
}

void DragZone::mouseUp (const juce::MouseEvent& e)
{
    dragging = false;
    repaint();
    if (! moved && getLocalBounds().contains (e.getPosition()) && onClick) onClick();   // solo le dieron clic
}

// ================= Pantalla de inicio =================
void SplashScreen::timerCallback()
{
    t += 1.0 / 60.0;
    if (! leaving && t > 1.6) dismiss();
    repaint();
}

void SplashScreen::dismiss()
{
    if (leaving) return;
    leaving = true;
    stopTimer();
    juce::Desktop::getInstance().getAnimator().fadeOut (this, 350);
    auto cb = onDone;
    juce::Timer::callAfterDelay (380, [cb] { if (cb) cb(); });
}

void SplashScreen::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    const auto c = getLocalBounds().toFloat().getCentre();
    const float pulse = 0.5f + 0.5f * (float) std::sin (t * 4.0);
    const float in = (float) juce::jlimit (0.0, 1.0, t / 0.45);
    Theme::drawGlow (g, c.translated (0, -30), 230.0f, Theme::neon.withAlpha (0.10f + 0.08f * pulse));

    if (logo.isValid())
    {
        const float size = 150.0f + 20.0f * in;
        g.setOpacity (in);
        g.drawImageWithin (logo, (int) (c.x - size / 2), (int) (c.y - size / 2 - 50), (int) size, (int) size, juce::RectanglePlacement::centred);
        g.setOpacity (1.0f);
    }
    g.setColour (Theme::text.withAlpha (in));
    g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    g.drawText ("MonoBoy-Lab", getLocalBounds().withY ((int) c.y + 50).withHeight (50), juce::Justification::centredTop);
    g.setColour (Theme::neon.withAlpha (in * (0.6f + 0.4f * pulse)));
    g.setFont (juce::FontOptions (15.0f));
    g.drawText ("Escalas  -  Melodias  -  Acordes  -  Lector de canciones", getLocalBounds().withY ((int) c.y + 100).withHeight (24), juce::Justification::centredTop);

    // barrita de carga
    auto bar = juce::Rectangle<float> (220.0f, 4.0f).withCentre ({ c.x, c.y + 150 });
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (Theme::neon);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, t / 1.5)), 2.0f);
}

// ================= Editor =================
EscalaLabEditor::EscalaLabEditor (EscalaLabProcessor& p)
    : AudioProcessorEditor (&p), proc (p), rhythmPad (p), roll (p)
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

    playButton.setColour (juce::TextButton::buttonOnColourId, Theme::playhead);
    playButton.setTooltip ("Reproducir o pausar (barra espaciadora)");
    playButton.onClick = [this] { proc.togglePreview(); };

    // ---- Estilo, BPM ----
    styleLabel (styleNameLabel, "Estilo");
    styleBox.setTooltip ("Estilo de la melodia. 'Sorpresa' hace cada variacion de un estilo distinto.");
    styleBox.addItemList (Styles::names(), 1);
    styleAtt = std::make_unique<ComboAttach> (proc.params, "style", styleBox);
    addAndMakeVisible (styleBox);
    addAndMakeVisible (styleNameLabel);

    styleLabel (bpmLabel, "BPM");
    styleLabel (descLabel, "", 12.0f, Theme::accentBoth);
    // BPM: lo escribes (clic en el número) o usas - / +
    bpmSlider.setSliderStyle (juce::Slider::IncDecButtons);
    bpmSlider.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 54, 26);
    bpmSlider.setTextBoxIsEditable (true);
    bpmSlider.setColour (juce::Slider::textBoxTextColourId, Theme::text);
    bpmSlider.setColour (juce::Slider::textBoxOutlineColourId, Theme::neon.withAlpha (0.6f));
    bpmSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0c110e));
    bpmSlider.setTooltip ("Haz clic en el numero y escribe el BPM (luego Enter), o usa - / +");
    bpmAtt = std::make_unique<SliderAttach> (proc.params, "bpm", bpmSlider);
    bpmSlider.setRange (40.0, 220.0, 1.0);
    bpmSlider.onValueChange = [this]
    {
        // si cambias el BPM a mano, dejamos de seguir el de FL
        if (proc.params.getRawParameterValue ("followHost")->load() > 0.5f && ! settingBpmFromCode)
            proc.setParamValue ("followHost", 0.0f);
    };
    followHostAtt = std::make_unique<ButtonAttach> (proc.params, "followHost", followHostToggle);
    followHostToggle.setColour (juce::ToggleButton::textColourId, Theme::text);
    followHostToggle.setColour (juce::ToggleButton::tickColourId, Theme::playhead);
    followHostToggle.setTooltip ("Encendido: usa el tempo de tu proyecto de FL. Apagado: usa el BPM de aqui.");
    for (auto* c : std::initializer_list<juce::Component*> { &bpmLabel, &bpmSlider, &followHostToggle, &descLabel }) addAndMakeVisible (c);
    playWithHostAtt = std::make_unique<ButtonAttach> (proc.params, "playWithHost", playWithHostToggle);
    playWithHostToggle.setColour (juce::ToggleButton::textColourId, Theme::text);
    playWithHostToggle.setTooltip ("Encendido: la melodia suena (y manda MIDI) cuando le das Play en FL. Apagado: solo suena con la barra espaciadora.");
    addAndMakeVisible (playWithHostToggle);
    stopButton.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xa0"));
    stopButton.setTooltip ("Detener y quitar el lugar que marcaste en la linea de tiempo");
    stopButton.onClick = [this] { proc.stopPreview(); roll.repaint(); loopRuler.repaint(); };
    clearButton.onClick = [this] { roll.clearMelody(); };
    saveButton.onClick = [this] { saveMidi(); };
    for (auto* b : std::initializer_list<juce::TextButton*> { &playButton, &stopButton, &clearButton, &saveButton }) addAndMakeVisible (b);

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
    loopRuler.setTooltip ("Repetir: jala las orillas verdes para escuchar solo esa parte (doble clic = toda). Tiempo: clic para que Play empiece ahi, o arrastra para marcar una parte.");
    loopRuler.onChange = [this] { updateEditButtons(); };
    addAndMakeVisible (loopRuler);

    selectAllButton.setTooltip ("Selecciona las notas de todas las capas prendidas (Ctrl + A). Para elegir solo algunas, arrastra un cuadro en una parte vacia.");
    shorterButton.setTooltip ("Acorta las notas seleccionadas (Shift + flecha izquierda)");
    longerButton.setTooltip ("Alarga las notas seleccionadas (Shift + flecha derecha)");
    deleteButton.setTooltip ("Borra las notas seleccionadas (Supr)");
    undoButton.setTooltip ("Regresa el ultimo cambio (Ctrl + Z)");
    redoButton.setTooltip ("Vuelve a hacer el cambio (Ctrl + Y)");
    fullLoopButton.setTooltip ("Quita la parte marcada y repite toda la melodia");
    copyNotesButton.setTooltip ("Copia las notas seleccionadas (Ctrl + C)");
    pasteNotesButton.setTooltip ("Pega las notas despues de las que copiaste y las deja seleccionadas para moverlas (Ctrl + V)");
    copyNotesButton.onClick  = [this] { roll.copySelected(); };
    pasteNotesButton.onClick = [this] { roll.paste(); };
    selectAllButton.onClick = [this] { if (roll.getNumSelected() > 0) roll.deselect(); else roll.selectAll(); };
    shorterButton.onClick   = [this] { roll.changeLength (-1.0); };
    longerButton.onClick    = [this] { roll.changeLength (1.0); };
    deleteButton.onClick    = [this] { roll.deleteSelected(); };
    undoButton.onClick      = [this] { roll.undo(); };
    redoButton.onClick      = [this] { roll.redo(); };
    fullLoopButton.onClick  = [this] { proc.clearLoop(); loopRuler.repaint(); roll.repaint(); updateEditButtons(); };
    for (auto* b : { &selectAllButton, &shorterButton, &longerButton, &copyNotesButton, &pasteNotesButton, &deleteButton, &undoButton, &redoButton }) addAndMakeVisible (b);
    addChildComponent (fullLoopButton);
    styleLabel (selectionLabel, "", 12.0f);
    selectionLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (selectionLabel);
    roll.onEditStateChanged = [this] { updateEditButtons(); };

    styleLabel (tipLabel, "Espacio = play/pausa  |  teclas 1-8 = variaciones  |  clic = poner nota  |  arrastrar en vacio = seleccionar varias  |  orillas de la nota = alargar o acortar  |  clic derecho = borrar  |  suelta un .mid aqui para abrirlo", 12.0f);
    addAndMakeVisible (tipLabel);

    addChildComponent (notePanel);
    addChildComponent (miniView);
    setResizable (true, true);
    setResizeLimits (1140, 700, 2400, 1500);
    setSize (1200, 820);

    // Empieza mostrando la zona de la tónica
    rollViewport.setViewPosition (0, roll.yForPitch ((proc.params.getRawParameterValue ("octave")->load() + 2) * 12) - 120);

    // ---- Me gusta / no me gusta ----
    likeButton.setColour (juce::TextButton::buttonOnColourId, Theme::neon);
    dislikeButton.setColour (juce::TextButton::buttonOnColourId, Theme::noteOut);
    likeButton.setTooltip ("Las proximas melodias se van a parecer a esta");
    dislikeButton.setTooltip ("Las proximas melodias van a evitar este estilo");
    likeButton.onClick = [this] { const int v = proc.getSelectedVariation(); proc.rateVariation (v, proc.getRating (v) == 1 ? 0 : 1); };
    dislikeButton.onClick = [this] { const int v = proc.getSelectedVariation(); proc.rateVariation (v, proc.getRating (v) == -1 ? 0 : -1); };
    addAndMakeVisible (likeButton);
    addAndMakeVisible (dislikeButton);

    // ---- Swing, humanizar, acordes ----
    styleLabel (swingLabel, "Swing");
    styleLabel (humanizeLabel, "Humanizar");
    for (auto* sl : { &swingSlider, &humanizeSlider }) { styleSlider (*sl); addAndMakeVisible (sl); }
    swingSlider.setTooltip ("Retrasa un poquito las notas del contratiempo (sabor afro, dancehall, reggaeton)");
    humanizeSlider.setTooltip ("Mueve un poquito el tiempo y la fuerza de cada nota para que no suene robotico");
    swingAtt = std::make_unique<SliderAttach> (proc.params, "swing", swingSlider);
    humanizeAtt = std::make_unique<SliderAttach> (proc.params, "humanize", humanizeSlider);
    addAndMakeVisible (swingLabel);
    addAndMakeVisible (humanizeLabel);
    chordsAtt = std::make_unique<ButtonAttach> (proc.params, "chords", chordsToggle);
    chordsToggle.setColour (juce::ToggleButton::textColourId, Theme::text);
    chordsToggle.setTooltip ("Genera tambien acordes (verde), bajo (naranja) y arpegio (rosa) en la misma escala. Prende o apaga cada capa arriba del piano roll.");
    chordsToggle.onClick = [this] { proc.generateVariations(); };
    addAndMakeVisible (chordsToggle);

    // ---- Presets ----
    presetBox.setTextWhenNothingSelected ("Presets...");
    presetBox.setTooltip ("Combinaciones listas (escala, estilo, sonido, BPM...)");
    presetBox.onChange = [this]
    {
        const auto name = presetBox.getText();
        if (name.isNotEmpty() && name != proc.currentPreset) proc.loadPreset (name);
    };
    savePresetButton.setTooltip ("Guardar tu combinacion actual como preset");
    savePresetButton.onClick = [this] { askPresetName(); };
    addAndMakeVisible (presetBox);
    addAndMakeVisible (savePresetButton);
    refreshPresetBox();

    // ---- Arrastrar y MIDI directo ----
    addAndMakeVisible (dragZone);
    if (MidiClipboard::isSupported())
    {
        dragZone.onClick = [this] { showCopyMenu(); };
        dragZone.onRejected = [this] { copyForFL (0, true); };
        for (auto& b : layerButtons) b.onRejected = [this] (int what) { copyForFL (what, true); };
    }
    // ---- Capas ----
    layersLabel.setText ("Capas:", juce::dontSendNotification);
    layersLabel.setColour (juce::Label::textColourId, Theme::text);
    layersLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (layersLabel);
    for (int i = 0; i < Pattern::numLayers; ++i)
    {
        layerButtons[i].setTooltip ("Clic: prender o apagar " + juce::String (Pattern::layerName (i)).toLowerCase()
                                    + ". Clic derecho: escuchar solo esta capa. Arrastrala a FL para llevarte solo esta capa en MIDI.");
        addAndMakeVisible (layerButtons[i]);
    }
    allLayersButton.setTooltip ("Escuchar todas las capas juntas");
    allLayersButton.onClick = [this] { for (int i = 0; i < Pattern::numLayers; ++i) proc.setLayerOn (i, true); repaint(); };
    addAndMakeVisible (allLayersButton);
    // ---- Melodías a partir de la elegida, e historial ----
    remixButton.setTooltip ("7 versiones de la melodia que estas viendo: de la 2 (parecida) a la 8 (muy distinta). La original queda en la 1.");
    newRhythmButton.setTooltip ("Deja las notas y cambia el ritmo de la melodia que estas viendo. La original queda en la 1.");
    newNotesButton.setTooltip ("Deja el ritmo y cambia las notas de la melodia que estas viendo. La original queda en la 1.");
    remixButton.onClick     = [this] { proc.remixSelected (MelodyGenerator::Remix::Variar); };
    newRhythmButton.onClick = [this] { proc.remixSelected (MelodyGenerator::Remix::Ritmo); };
    newNotesButton.onClick  = [this] { proc.remixSelected (MelodyGenerator::Remix::Notas); };
    backButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x90"));
    forwardButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x92"));   // flechas y no triangulos: el triangulo es Play
    backButton.setTooltip ("Regresar a las 8 melodias de antes");
    forwardButton.setTooltip ("Volver a las 8 melodias siguientes");
    backButton.onClick    = [this] { proc.goBack(); };
    forwardButton.onClick = [this] { proc.goForward(); };
    for (auto* btn : { &remixButton, &newRhythmButton, &newNotesButton, &backButton, &forwardButton }) addAndMakeVisible (btn);
    midiHelpButton.setTooltip ("Como mandar las notas directo a otro instrumento de FL, sin arrastrar");
    midiHelpButton.onClick = [this] { showMidiHelp(); };
    addAndMakeVisible (midiHelpButton);
    copyButton.setTooltip ("Copia las notas y pegalas en el piano roll de FL con Ctrl + Shift + V, sin arrastrar nada");
    copyButton.setColour (juce::TextButton::buttonColourId, Theme::neon);
    copyButton.onClick = [this] { showCopyMenu(); };
    addChildComponent (copyButton);
    copyButton.setVisible (MidiClipboard::isSupported());
    if (MidiClipboard::isSupported()) FlScript::install (FlScript::findFolders());   // que FL ya lo tenga en su lista

    // ---- Lector de canciones ----
    songButton.setColour (juce::TextButton::buttonColourId, Theme::accent1);

    songButton.setTooltip ("Sube una cancion: te digo tonalidad, escala y BPM, y la separo en pistas");
    songButton.onClick = [this] { showSongPanel (! songPanel.isVisible()); };
    songPanel.onClose = [this] { showSongPanel (false); };
    songPanel.onMelodyFromFile = [this] (juce::File f) { showVoicePanel (true); voicePanel.loadFile (f, true, proc.lastAnalysis.bpm); };
    songPanel.onStemToMidi = [this] (juce::File f, int octave)
    {
        showVoicePanel (true);
        voicePanel.loadFile (f, true, proc.lastAnalysis.bpm, octave);
    };
    songPanel.onLayersPasted = [this]
    {
        juce::Component::SafePointer<EscalaLabEditor> safe (this);
        juce::Timer::callAfterDelay (1600, [safe] { if (safe != nullptr) safe->showSongPanel (false); });
    };
    voiceButton.setColour (juce::TextButton::buttonColourId, Theme::accentRoot);
    voiceButton.setTooltip ("Tararea o toca una melodia y la paso al piano roll");
    voiceButton.onClick = [this] { showVoicePanel (! voicePanel.isVisible()); };
    voicePanel.onClose = [this] { showVoicePanel (false); };
    voicePanel.onPasted = [this]
    {
        juce::Component::SafePointer<EscalaLabEditor> safe (this);
        juce::Timer::callAfterDelay (900, [safe] { if (safe != nullptr) safe->showVoicePanel (false); });
    };
    addAndMakeVisible (voiceButton);
    addAndMakeVisible (songButton);

    // ---- Sonido para escuchar ----
    soundBox.addItemList (Sounds::names(), 1);
    soundBox.setTooltip ("Sonido para escuchar la melodia (el MIDI que exportas no cambia)");
    soundAtt = std::make_unique<ComboAttach> (proc.params, "sound", soundBox);
    soundBox.onChange = [this] { previewNote (60 + proc.getRoot()); };
    addAndMakeVisible (soundBox);
    addChildComponent (songPanel);
    addChildComponent (voicePanel);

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

    // Pantalla de inicio (una vez por cada vez que cargas el plugin)
    if (! proc.splashShown)
    {
        proc.splashShown = true;
        splash = std::make_unique<SplashScreen> (logo);
        splash->onDone = [safe = juce::Component::SafePointer<EscalaLabEditor> (this)] { if (safe) safe->splash.reset(); };
        addAndMakeVisible (*splash);
        splash->setBounds (getLocalBounds());
    }
}

EscalaLabEditor::~EscalaLabEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void EscalaLabEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    const float W = (float) getWidth(), H = (float) getHeight();
    Theme::drawGlow (g, { W * 0.5f, 170.0f }, W * 0.45f, Theme::neon.withAlpha (0.035f));

    if (logo.isValid())
    {
        Theme::drawGlow (g, { 34.0f, 25.0f }, 30.0f, Theme::neon.withAlpha (0.12f));
        g.drawImageWithin (logo, 12, 3, 46, 42, juce::RectanglePlacement::centred);
    }
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText ("MonoBoy-Lab", logo.isValid() ? 64 : 16, 6, 200, 28, juce::Justification::centredLeft);
    g.setColour (Theme::neon.withAlpha (0.8f));
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (juce::String ("version ") + MONOBOY_VERSION, logo.isValid() ? 66 : 18, 32, 120, 12, juce::Justification::centredLeft);

    // Panel de escalas (borde neón) y panel del generador (vidrio oscuro)
    Theme::drawNeonPanel (g, { 12.0f, 52.0f, W - 24.0f, 74.0f }, 14.0f);
    {
        juce::Rectangle<float> gen { 12.0f, 134.0f, W - 24.0f, 120.0f };
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0f1311), gen.getX(), gen.getY(), juce::Colour (0xff070908), gen.getX(), gen.getBottom(), false));
        g.fillRoundedRectangle (gen, 14.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (gen, 14.0f, 1.0f);
    }
    Theme::drawNeonPanel (g, { 9.0f, 287.0f, W - 18.0f, H - 287.0f - 67.0f }, 12.0f);

    // Leyenda de colores
    auto legend = [&] (int x, juce::Colour c, const juce::String& t)
    {
        Theme::drawGlow (g, { x + 6.0f, 271.0f }, 9.0f, c.withAlpha (0.35f));
        g.setColour (c);
        g.fillEllipse ((float) x + 1.0f, 266.0f, 10.0f, 10.0f);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (t, x + 16, 260, 160, 22, juce::Justification::centredLeft);
        return x + 16 + juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.0f)), t) + 16;
    };
    int x = 16;
    x = legend (x, Theme::accentRoot, "Tonica");
    x = legend (x, Theme::accent1, "Escala 1");
    x = legend (x, Theme::accent2, "Escala 2");
    x = legend (x, Theme::accentBoth, "Las dos / acordes");
    legend (x, Theme::noteOut, "Fuera de escala");
}

// ================= Aviso y vista al arrastrar =================
void NotePanel::show (const juce::String& newTitle, const juce::String& newText, int seconds)
{
    title = newTitle;
    text = newText;
    setVisible (true);
    toFront (false);
    repaint();
    startTimer (seconds * 1000);
}

void NotePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (Theme::bg);
    g.fillRoundedRectangle (r, 14.0f);
    Theme::drawNeonPanel (g, r, 14.0f);
    auto in = getLocalBounds().reduced (22, 16);
    g.setColour (Theme::neon);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText (title, in.removeFromTop (26), juce::Justification::centredLeft);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Clic aqui para cerrar", in.removeFromBottom (18), juce::Justification::centredRight);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (text, in, juce::Justification::topLeft, 14);
}

void DragMiniView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    Theme::drawNeonPanel (g, getLocalBounds().toFloat().reduced (3.0f), 12.0f);
    auto in = getLocalBounds().reduced (14, 10);
    g.setColour (Theme::neon);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText ("Suelta el MIDI en FL", in.removeFromTop (22), juce::Justification::centredLeft);
    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (12.5f));
    g.drawFittedText ("En tu instrumento del Channel Rack o en su Piano roll", in, juce::Justification::topLeft, 2);
}

void EscalaLabEditor::fileDragStarted()
{
    if (! sizeBeforeDrag.isEmpty()) return;
    sizeBeforeDrag = getLocalBounds();
    miniView.setVisible (true);
    miniView.toFront (false);
    setResizeLimits (200, 60, 2400, 1500);
    setSize (300, 80);
}

void EscalaLabEditor::fileDragEnded()
{
    if (sizeBeforeDrag.isEmpty()) return;
    const auto before = sizeBeforeDrag;
    sizeBeforeDrag = {};
    miniView.setVisible (false);
    setSize (before.getWidth(), before.getHeight());
    setResizeLimits (1140, 700, 2400, 1500);
}

void EscalaLabEditor::resized()
{
    if (! sizeBeforeDrag.isEmpty()) { miniView.setBounds (getLocalBounds()); return; }
    notePanel.setBounds (getLocalBounds().withSizeKeepingCentre (640, 300));
    const int w = getWidth(), h = getHeight();

    // ---- Encabezado ----
    songButton.setBounds (204, 9, 132, 30);
    voiceButton.setBounds (340, 9, 100, 30);
    presetBox.setBounds (446, 10, 180, 28);
    savePresetButton.setBounds (628, 8, 36, 32);
    soundBox.setBounds (670, 10, juce::jmax (120, w - 386 - 670), 28);
    bpmLabel.setBounds (w - 378, 10, 34, 26);
    bpmSlider.setBounds (w - 344, 9, 120, 30);
    followHostToggle.setBounds (w - 220, 10, 100, 26);
    volumeSlider.setBounds (w - 114, 10, 102, 24);
    volumeSlider.setTooltip ("Volumen");
    volumeLabel.setVisible (false);

    // ---- Escalas ----
    const int col = (w - 40) / 4;
    rootLabel.setBounds (20, 56, col, 18);
    rootBox.setBounds (20, 74, col - 20, 26);
    scale1Label.setBounds (20 + col, 56, col, 18);
    scale1Box.setBounds (20 + col, 74, col - 20, 26);
    feeling1.setBounds (20 + col, 101, col - 10, 18);
    scale2Label.setBounds (20 + col * 2, 56, col, 18);
    scale2Box.setBounds (20 + col * 2, 74, col - 20, 26);
    feeling2.setBounds (20 + col * 2, 101, col - 10, 18);
    notesLabel.setBounds (20 + col * 3, 58, col - 10, 62);

    // ---- Generador: fila 1 ----
    int x = 20;
    generateButton.setBounds (x, 140, 160, 42);  x += 166;
    styleBox.setBounds (x, 147, 150, 28);         x += 158;
    for (auto& b : variationButtons) { b.setBounds (x, 140, 42, 42); x += 44; }
    x += 6;
    likeButton.setBounds (x, 140, 84, 42);        x += 86;
    dislikeButton.setBounds (x, 140, 102, 42);    x += 108;
    playButton.setBounds (x, 140, 72, 42);        x += 74;
    stopButton.setBounds (x, 140, 40, 42);        x += 44;
    clearButton.setBounds (x, 140, juce::jmin (84, w - 24 - x), 42);

    // ---- Generador: fila 2 ----
    int px = 20;
    auto place = [&] (juce::Component& label, juce::Component& ctl, int width)
    {
        label.setBounds (px, 188, width, 18);
        ctl.setBounds (px, 208, width, 26);
        px += width + 14;
    };
    place (barsLabel, barsBox, 66);
    place (octaveLabel, octaveSlider, 108);
    place (densityLabel, densitySlider, 128);
    place (jumpsLabel, jumpsSlider, 128);
    place (swingLabel, swingSlider, 90);
    place (humanizeLabel, humanizeSlider, 90);
    chordsToggle.setBounds (px, 208, 104, 26);
    px += 112;
    densityLabel.setText ("Notas", juce::dontSendNotification);
    jumpsLabel.setText ("Saltos", juce::dontSendNotification);

    rhythmLabel.setBounds (px, 186, w - px - 150, 20);
    rhythmLabel.setText ("Tu ritmo (clic en los cuadros):", juce::dontSendNotification);
    useRhythmToggle.setBounds (w - 148, 186, 130, 20);
    useRhythmToggle.setButtonText ("Usar mi ritmo");
    rhythmPad.setBounds (px, 208, w - px - 22, 30);

    descLabel.setBounds (w - 560, 260, 546, 22);
    descLabel.setJustificationType (juce::Justification::centredRight);

    // ---- Piano roll (más grande) ----
    const int bottom = 68;
    layersLabel.setBounds (14, 290, 56, 26);
    int lx = 70;
    for (auto& b : layerButtons) { b.setBounds (lx, 288, 118, 30); lx += 122; }
    allLayersButton.setBounds (lx + 4, 290, 64, 26);
    int rx = w - 14;
    for (auto [btn, bw] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &forwardButton, 34 }, { &backButton, 34 }, { &newNotesButton, 104 }, { &newRhythmButton, 96 }, { &remixButton, 100 } })
    {
        btn->setBounds (rx - bw, 288, bw, 30);
        rx -= bw + 5;
    }
    int ex = 12;
    for (auto [btn, bw] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &selectAllButton, 142 }, { &shorterButton, 104 }, { &longerButton, 104 }, { &copyNotesButton, 70 }, { &pasteNotesButton, 66 }, { &deleteButton, 70 }, { &undoButton, 84 }, { &redoButton, 78 } })
    {
        btn->setBounds (ex, 320, bw, 28);
        ex += bw + 3;
    }
    fullLoopButton.setBounds (w - 14 - 110, 320, 110, 28);
    selectionLabel.setBounds (ex + 6, 320, w - 14 - 116 - ex - 6, 28);
    rollViewport.setBounds (12, 393, w - 24, h - 399 - bottom);
    roll.setSize (rollViewport.getMaximumVisibleWidth(), roll.getTotalHeight());
    loopRuler.setBounds (12, 351, roll.getWidth(), 42);

    // ---- Abajo ----
    const int by = h - bottom + 8;
    const int dragW = w - 24 - 150 - 160 - 24 - 136;
    const int copyW = MidiClipboard::isSupported() ? juce::jmin (270, dragW / 2) : 0;
    copyButton.setBounds (10, by, copyW, 38);
    dragZone.setBounds (10 + copyW + (copyW > 0 ? 6 : 0), by, dragW - copyW - (copyW > 0 ? 6 : 0), 38);
    playWithHostToggle.setBounds (16 + dragW + 2, by + 7, 130, 24);
    midiHelpButton.setBounds (16 + dragW + 136, by, 156, 38);
    saveButton.setBounds (w - 146, by, 136, 38);
    tipLabel.setBounds (10, h - 20, w - 20, 18);

    songPanel.setBounds (6, 50, w - 12, h - 56);   // el lector ocupa toda la pantalla
    voicePanel.setBounds (6, 50, w - 12, h - 56);
    if (splash != nullptr) splash->setBounds (getLocalBounds());
}

void EscalaLabEditor::updateEditButtons()
{
    const int n = roll.getNumSelected();
    selectAllButton.setButtonText (n > 0 ? "Quitar seleccion" : "Seleccionar todas");
    selectAllButton.setEnabled (n > 0 || roll.hasNotes());
    for (auto* b : { &shorterButton, &longerButton, &deleteButton, &copyNotesButton }) b->setEnabled (n > 0);
    pasteNotesButton.setEnabled (roll.canPaste());
    undoButton.setEnabled (roll.canUndo());
    redoButton.setEnabled (roll.canRedo());
    selectionLabel.setText (n == 0 ? juce::String ("Arrastra un cuadro para elegir varias")
                                   : n == 1 ? juce::String ("1 nota: arrastrala o usa las flechas")
                                            : juce::String (n) + " notas: arrastra una y se mueven todas", juce::dontSendNotification);
    double a, b;
    fullLoopButton.setVisible (proc.getLoop (roll.getLengthSteps(), a, b));
    loopRuler.repaint();   // el largo de la melodia pudo cambiar
}

void EscalaLabEditor::updateLayerButtons()
{
    const auto p = proc.getPattern();
    for (int i = 0; i < Pattern::numLayers; ++i)
    {
        layerButtons[i].count = (int) p.layer (i).size();
        layerButtons[i].repaint();
    }
}

void EscalaLabEditor::refreshPresetBox()
{
    presetBox.clear (juce::dontSendNotification);
    auto names = proc.getPresetNames();
    for (int i = 0; i < names.size(); ++i) presetBox.addItem (names[i], i + 1);
    const int idx = names.indexOf (proc.currentPreset);
    if (idx >= 0) presetBox.setSelectedItemIndex (idx, juce::dontSendNotification);
}

void EscalaLabEditor::askPresetName()
{
    auto* aw = new juce::AlertWindow ("Guardar preset", "Ponle nombre a tu combinacion:", juce::MessageBoxIconType::NoIcon, this);
    aw->setLookAndFeel (&glassLnf);
    aw->addTextEditor ("name", "Mi preset");
    aw->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int result)
    {
        if (result == 1)
        {
            proc.savePreset (aw->getTextEditorContents ("name"));
            refreshPresetBox();
        }
    }), true);
}

void EscalaLabEditor::showMidiHelp()
{
    notePanel.show ("Mandar las notas directo a otro instrumento",
        "Enciende 'Sonar con FL' (abajo): asi MonoBoy-Lab manda sus notas por MIDI\n"
        "cuando FL esta en Play (melodia por el canal 1 y acordes por el canal 2).\n\n"
        "1. En FL, abre MonoBoy-Lab, clic en el engrane (arriba a la izquierda)\n"
        "    y en 'MIDI' pon 'Output port' = 1.\n"
        "2. Abre el instrumento que quieres que suene (por ejemplo un piano),\n"
        "    clic en su engrane y pon 'Input port' = 1.\n"
        "3. Dale Play: el piano toca tu melodia. Para tenerla en su piano roll,\n"
        "    graba con el boton de grabar de FL.\n\n"
        "Tip: baja el volumen de MonoBoy-Lab si solo quieres oir el otro instrumento.",
        60);
}

void EscalaLabEditor::updateLikeButtons()
{
    const int r = proc.getRating (proc.getSelectedVariation());
    likeButton.setToggleState (r == 1, juce::dontSendNotification);
    dislikeButton.setToggleState (r == -1, juce::dontSendNotification);
    const int likes = proc.getNumLikes();
    generateButton.setButtonText (likes > 0 ? "Generar (" + juce::String (likes) + " me gusta)" : "Generar melodias");
}

void EscalaLabEditor::showVoicePanel (bool show)
{
    if (show && songPanel.isVisible()) showSongPanel (false);
    voicePanel.setVisible (show);
    voiceButton.setButtonText (show ? "Volver" : "Voz a MIDI");
    if (show) voicePanel.toFront (false);
    proc.stopPreview();
    grabKeyboardFocus();
}

void EscalaLabEditor::showSongPanel (bool show)
{
    if (show && voicePanel.isVisible()) showVoicePanel (false);
    songPanel.setVisible (show);
    songButton.setButtonText (show ? "Volver al piano roll" : "Analizar cancion");
    if (show) songPanel.toFront (false);
}

bool EscalaLabEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (FileDrag::isActive()) return false;   // es nuestro propio MIDI de camino a FL
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg;mid;midi"))
            return true;
    return false;
}

void EscalaLabEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("mid;midi")) { loadMidiFile (juce::File (f)); return; }
        else if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg"))
        {
            if (voicePanel.isVisible()) { voicePanel.loadFile (juce::File (f), false); return; }
            showSongPanel (true);
            songPanel.startAnalysis (juce::File (f));
            return;
        }
}

// Un MIDI que sueltas encima: se reparte en capas y queda listo para darle Play.
void EscalaLabEditor::loadMidiFile (const juce::File& f)
{
    double bpm = 0.0;
    auto r = LayerSplitter::readMidiFile (f, bpm);
    if (! r.ok)
    {
        notePanel.show ("MIDI", r.error, 10);
        return;
    }
    // empieza en el compás de la primera nota
    if (bpm <= 0.0) bpm = 120.0;   // lo que dice el estándar MIDI cuando no trae tempo
    double first = 1.0e9, last = 0.0;
    for (const auto& n : r.notes) first = juce::jmin (first, n.start);
    const double bar = 240.0 / bpm, shift = std::floor (first / bar + 1.0e-6) * bar;
    for (auto& n : r.notes) { n.start -= shift; n.end -= shift; last = juce::jmax (last, n.end); }

    SplitOptions so;
    so.bpm = bpm;
    so.bars = juce::jlimit (1, 16, (int) std::ceil (last / bar - 0.05));
    auto p = LayerSplitter::split (r, so);
    p.description = "Tu MIDI: " + f.getFileNameWithoutExtension() + (last > 16.5 * bar ? "  (primeros 16 compases)" : "");
    proc.stopPreview();
    proc.setParamValue ("followHost", 0.0f);
    proc.setParamValue ("bpm", (float) bpm);
    // la escala de ese MIDI, para que los colores del piano roll ayuden
    float hist[12] = {};
    for (int i = 0; i < Pattern::numLayers; ++i)
        for (const auto& n : p.layer (i)) hist[n.pitch % 12] += (float) n.length;
    const auto [root, minor] = MelodyDetector::keyOf (hist);
    proc.setParamValue ("root", (float) root);
    proc.setParamValue ("scale1", minor ? 1.0f : 0.0f);
    proc.setParamValue ("scale2", 0.0f);
    proc.clearLoop();
    proc.setPattern (p);
    for (int i = 0; i < Pattern::numLayers; ++i) proc.setLayerOn (i, true);
    showSongPanel (false);
    showVoicePanel (false);
}

// Con varias capas pregunta cuál: en FL cada una suele ir en su propio instrumento.
void EscalaLabEditor::showCopyMenu()
{
    const auto p = proc.getPlaybackPattern();
    std::vector<int> used;
    for (int i = 0; i < Pattern::numLayers; ++i) if (! p.layer (i).empty()) used.push_back (i);
    if (used.size() < 2) { copyForFL (0); return; }

    juce::PopupMenu m;
    m.addSectionHeader ("Que quieres copiar?");
    m.addItem (1, "Todo junto");
    for (int i : used) m.addItem (i + 2, "Solo " + juce::String (Pattern::layerName (i)).toLowerCase());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (copyButton),
                     [safe = juce::Component::SafePointer<EscalaLabEditor> (this)] (int r) { if (safe && r > 0) safe->copyForFL (r - 1); });
}

void EscalaLabEditor::copyForFL (int what, bool afterFailedDrag)
{
    const auto p = proc.getPlaybackPattern();
    const auto midi = MelodyGenerator::midiForClipboard (p, proc.getEffectiveBpm(), what);
    const bool copied = MidiClipboard::copy (midi);
    const bool script = FlScript::send (p, what, FlScript::findFolders());   // el otro camino: menú de scripts del piano roll
    const bool ok = copied || script;
    copyButton.setButtonText (ok ? "Copiado! Ctrl+Shift+V en FL" : midi.isEmpty() ? "No hay notas" : "No se pudo, intenta otra vez");
    juce::Timer::callAfterDelay (6000, [safe = juce::Component::SafePointer<EscalaLabEditor> (this)]
                                 { if (safe) safe->copyButton.setButtonText ("Copiar para FL"); });
    if (! ok || (copyHelpShown && ! afterFailedDrag)) return;
    copyHelpShown = true;
    juce::String text = afterFailedDrag ? "Sueltalo encima del nombre de tu instrumento en el Channel Rack, o adentro de su Piano roll.\n\n"
                                          "Tambien ya te copie las notas:\n" : "";
    text << "1. En FL: clic derecho en tu instrumento > Piano roll.\n"
            "2. Presiona Ctrl + Shift + V. Si sale una ventana, pica Accept.\n";
    if (script) text << "\nSi no se pega: en el Piano roll abre Tools (la llave) > Script > MonoBoy-Lab. Despues basta con Ctrl + Alt + Y.\n";
    notePanel.show (afterFailedDrag ? "Ahi no se pudo soltar" : "Notas copiadas", text, 30);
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
    const bool hasMelody = ! proc.getPattern().notes.empty();
    for (auto* b : { &remixButton, &newRhythmButton, &newNotesButton }) b->setEnabled (hasMelody);
    backButton.setEnabled (proc.canGoBack());
    forwardButton.setEnabled (proc.canGoForward());
}

void EscalaLabEditor::timerCallback()
{
    const int v = proc.patternVersion.load();
    if (v != lastPatternVersion)
    {
        lastPatternVersion = v;
        const bool editedByHand = v == roll.getOwnVersion();
        if (! editedByHand) roll.refreshFromProcessor();
        rhythmPad.repaint();
        updateVariationButtons();
        updateLikeButtons();
        // si la melodía quedó fuera de la vista, centrarla (pero no mientras la editas: la vista no debe brincar)
        if (! editedByHand)
        {
            const auto pat = proc.getPattern();
            if (! pat.notes.empty())
            {
                double sum = 0; for (auto& n : pat.notes) sum += n.pitch;
                const int y = roll.yForPitch ((int) std::round (sum / pat.notes.size()));
                const auto view = rollViewport.getViewArea();
                if (y < view.getY() + 30 || y > view.getBottom() - 30)
                    rollViewport.setViewPosition (0, juce::jmax (0, y - view.getHeight() / 2));
            }
        }
        updateLayerButtons();
    }

    int layersOn = 0;
    for (int i = 0; i < Pattern::numLayers; ++i) layersOn |= (proc.isLayerOn (i) ? 1 : 0) << i;
    if (layersOn != lastLayersOn) { lastLayersOn = layersOn; roll.layersChanged(); }

    const auto m1 = proc.getScaleMask1(), m2 = proc.getScaleMask2();
    if (m1 != lastMask1 || m2 != lastMask2 || proc.getRoot() != lastRoot)
    {
        lastMask1 = m1; lastMask2 = m2; lastRoot = proc.getRoot();
        updateScaleInfo();
        roll.repaint();
    }

    if (proc.getPlayheadSteps() != roll.getPlayhead()) loopRuler.repaint();
    roll.setPlayhead (proc.getPlayheadSteps());
    {
        const auto d = proc.getPattern().description;
        const auto text = d.isEmpty() ? juce::String() : "Variacion " + juce::String (proc.getSelectedVariation() + 1) + ":  " + d;
        if (descLabel.getText() != text) descLabel.setText (text, juce::dontSendNotification);
        const bool follow = proc.params.getRawParameterValue ("followHost")->load() > 0.5f;
        bpmSlider.setAlpha (follow ? 0.55f : 1.0f);
    }
    playButton.setPlaying (proc.isPreviewing());

    // La barra espaciadora también funciona dentro de FL (FL a veces se queda con la tecla):
    // si el mouse está sobre el plugin o el plugin tiene el foco, revisamos la tecla directamente.
    const bool enterDown = juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey);
    const bool typing = isTypingInTextBox();
    if (enterDown && ! enterWasDown && isShowing() && (isMouseOnTop() || hasKeyboardFocus (true))
        && ! typing && ! wasTyping)
        togglePlayFromKey();
    enterWasDown = enterDown;
    wasTyping = typing;
}

// Después de arrastrar algo a FL, JUCE no se entera de dónde quedó el mouse hasta que se mueve: por eso se revisa la posición.
bool EscalaLabEditor::isMouseOnTop() const
{
    if (isMouseOver (true)) return true;
    const auto pos = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
    if (! getScreenBounds().toFloat().contains (pos)) return false;
    auto* peer = getPeer();   // y que no haya otra ventana encima
    return peer != nullptr && peer->contains (peer->globalToLocal (pos).roundToInt(), true);
}

bool EscalaLabEditor::isTypingInTextBox() const
{
    auto* f = juce::Component::getCurrentlyFocusedComponent();
    return f != nullptr && dynamic_cast<juce::TextEditor*> (f) != nullptr;
}

void EscalaLabEditor::togglePlayFromKey()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastKeyToggle < 250) return; // que no cuente doble (tecla + revisión)
    lastKeyToggle = now;
    if (voicePanel.isVisible() && voicePanel.isRecordingNow()) return;
    proc.togglePreview();
}

// Espacio = reproducir / pausar (cuando el plugin tiene el foco)
bool EscalaLabEditor::keyPressed (const juce::KeyPress& key)
{
    if (voicePanel.isVisible() && (key.getKeyCode() == 'R' || key.getKeyCode() == 'r'))
    {
        voicePanel.toggleRecording();
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::spaceKey)
    {
        // dejarla presionada no debe prender y apagar a cada rato
        if (! isTypingInTextBox() && ! wasTyping && ! enterWasDown) togglePlayFromKey();
        enterWasDown = true;
        return true;
    }
    if (! voicePanel.isVisible() && ! songPanel.isVisible() && roll.handleKey (key)) return true;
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
