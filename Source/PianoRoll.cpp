#include "PianoRoll.h"
#include "Theme.h"

PianoRoll::PianoRoll (EscalaLabProcessor& p) : proc (p)
{
    refreshFromProcessor();
}

double PianoRoll::stepWidth() const
{
    return (getWidth() - keyWidth) / (double) juce::jmax (1, pattern.lengthSteps);
}

juce::Rectangle<float> PianoRoll::noteBounds (const MelodyNote& n) const
{
    return { xForStep (n.start) + 1.0f, (float) yForPitch (n.pitch) + 1.0f,
             juce::jmax (3.0f, (float) (n.length * stepWidth()) - 2.0f), (float) rowHeight - 3.0f };
}

// La nota que está debajo del mouse, en las capas prendidas (la melodía va encima de las demás).
bool PianoRoll::noteAt (juce::Point<int> pos, Ref& found) const
{
    const int pitch = pitchForY (pos.y);
    const double step = stepForX (pos.x);
    for (int l = 0; l < Pattern::numLayers; ++l)
    {
        if (! proc.isLayerOn (l)) continue;
        const auto& list = pattern.layer (l);
        for (int i = (int) list.size() - 1; i >= 0; --i)
        {
            const auto& n = list[(size_t) i];
            if (n.pitch == pitch && step >= n.start && step < n.start + n.length) { found = { l, i }; return true; }
        }
    }
    return false;
}

void PianoRoll::renderBackground (juce::Graphics& g)
{
    const auto m1 = proc.getScaleMask1();
    const auto m2 = proc.getScaleMask2();
    const int root = proc.getRoot();
    const int w = getWidth();
    const double sw = stepWidth();

    g.fillAll (Theme::rollBg);

    // ---- Filas ----
    for (int pitch = EscalaLabProcessor::lowestNote; pitch <= EscalaLabProcessor::highestNote; ++pitch)
    {
        const int y = yForPitch (pitch);
        const int pc = pitch % 12;
        const bool in1 = m1[(size_t) pc], in2 = m2[(size_t) pc];
        const bool isRoot = pc == root;

        juce::Colour row = Theme::rowOut;
        if (in1 && in2)  row = Theme::rowBoth;
        else if (in1)    row = Theme::rowScale1;
        else if (in2)    row = Theme::rowScale2;
        if (isRoot && (in1 || in2)) row = Theme::rowRoot;

        g.setColour (row);
        g.fillRect (keyWidth, y, w - keyWidth, rowHeight);
        g.setColour (Theme::gridLine);
        g.drawHorizontalLine (y + rowHeight - 1, (float) keyWidth, (float) w);

        // ---- Teclado a la izquierda: cada tecla dice su nota ----
        const bool black = juce::MidiMessage::isMidiNoteBlack (pitch);
        g.setColour (black ? Theme::keyBlack : Theme::keyWhite);
        g.fillRect (0, y, keyWidth - 6, rowHeight);
        g.setColour (Theme::rollText.withAlpha (pc == 0 || pc == 5 ? 0.55f : 0.2f));
        g.drawHorizontalLine (y + rowHeight - 1, 0.0f, keyWidth - 6.0f);

        // marquita de color en la tecla si está en la escala
        g.setColour (Theme::rowOut);
        g.fillRect (keyWidth - 6, y, 6, rowHeight);
        if (in1 || in2)
        {
            g.setColour (isRoot ? Theme::rollRoot : (in1 && in2 ? Theme::rollBoth : (in1 ? Theme::rollScale1 : Theme::rollScale2)));
            g.fillRect (keyWidth - 6, y, 6, rowHeight - 1);
        }

        const auto ink = black ? juce::Colours::white : Theme::rollText;
        g.setColour (ink);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (Scales::noteName (pc).upToFirstOccurrenceOf (" ", false, false), 6, y, 36, rowHeight, juce::Justification::centredLeft);
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (Scales::shortNoteName (pitch), 40, y, keyWidth - 50, rowHeight, juce::Justification::centredRight);
    }

    // ---- Líneas verticales (tiempos y compases) ----
    for (int s = 0; s <= pattern.lengthSteps; ++s)
    {
        const float x = (float) (keyWidth + s * sw);
        if (s % 16 == 0)      g.setColour (Theme::barLine);
        else if (s % 4 == 0)  g.setColour (Theme::beatLine);
        else                  g.setColour (Theme::gridLine);
        g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
    }

}

void PianoRoll::paint (juce::Graphics& g)
{
    const auto m1 = proc.getScaleMask1();
    const auto m2 = proc.getScaleMask2();
    const int root = proc.getRoot();

    // fondo desde la imagen guardada (mucho más ligero para FL)
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    juce::String key;
    key << getWidth() << "x" << getHeight() << "@" << scale << "|" << root << "|" << pattern.lengthSteps << "|";
    for (int i = 0; i < 12; ++i) key << (m1[(size_t) i] ? "1" : "0") << (m2[(size_t) i] ? "1" : "0");
    if (key != bgKey || ! bgCache.isValid())
    {
        bgKey = key;
        bgCache = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt (getWidth() * scale)),
                               juce::jmax (1, juce::roundToInt (getHeight() * scale)), false);
        juce::Graphics bg (bgCache);
        bg.addTransform (juce::AffineTransform::scale (scale));
        renderBackground (bg);
    }
    g.drawImageTransformed (bgCache, juce::AffineTransform::scale (1.0f / scale));

    // ---- Lo que queda fuera de la barra de repetir se ve apagado ----
    double loopA, loopB;
    const bool looping = proc.getLoop (pattern.lengthSteps, loopA, loopB);

    // ---- Notas: primero el acompañamiento (arpegio, bajo, acordes) y encima la melodía ----
    for (int l : { 3, 2, 1, 0 })
    {
        const bool on = proc.isLayerOn (l);
        const auto& list = pattern.layer (l);
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto& n = list[(size_t) i];
            if (n.pitch < EscalaLabProcessor::lowestNote || n.pitch > EscalaLabProcessor::highestNote) continue;
            const auto pc = (size_t) (n.pitch % 12);
            auto c = Theme::rollLayer (l);
            if (l == 0 && ! (m1[pc] || m2[pc])) c = Theme::rollNoteOut;
            else if (l == 0 && (int) pc == root) c = Theme::rollRoot;
            const auto r = noteBounds (n);
            const bool playing = on && playhead >= n.start && playhead < n.start + n.length;
            const bool chosen = on && isSelected ({ l, i });

            // plano y mate, sin brillos; las notas más suaves se ven un poco más claras
            auto fill = c.interpolatedWith (juce::Colours::white, l == 0 ? juce::jlimit (0.0f, 0.35f, (110 - n.velocity) / 150.0f) : 0.45f);
            if (playing) fill = c.darker (0.45f);
            g.setColour (on ? fill : c.withAlpha (0.15f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (on ? c.darker (0.5f) : c.withAlpha (0.3f));
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
            if (chosen)
            {
                g.setColour (Theme::rollText);
                g.drawRoundedRectangle (r.expanded (1.0f), 4.0f, 2.2f);
            }
            if (on && r.getWidth() > 20.0f)   // rayita: de aquí se jala para alargar o acortar
            {
                g.setColour ((l == 0 || playing ? juce::Colours::white : c.darker (0.5f)).withAlpha (0.8f));
                g.fillRect (r.getRight() - 5.0f, r.getY() + 3.0f, 1.5f, r.getHeight() - 6.0f);
            }
        }
    }

    if (looping)
    {
        const float xa = xForStep (loopA), xb = xForStep (loopB), h = (float) getHeight();
        g.setColour (Theme::rollShade);
        g.fillRect ((float) keyWidth, 0.0f, xa - keyWidth, h);
        g.fillRect (xb, 0.0f, getWidth() - xb, h);
        g.setColour (Theme::loopHandle);
        g.fillRect (xa - 1.0f, 0.0f, 2.0f, h);
        g.fillRect (xb - 1.0f, 0.0f, 2.0f, h);
    }

    // ---- Línea de reproducción ----
    if (playhead >= 0.0)
    {
        g.setColour (Theme::rollPlayhead);
        g.fillRect (xForStep (playhead), 0.0f, 2.0f, (float) getHeight());
    }

    // ---- Cuadro para seleccionar ----
    if (drag == Drag::lasso && ! lasso.isEmpty())
    {
        g.setColour (Theme::rollScale1.withAlpha (0.15f));
        g.fillRect (lasso);
        g.setColour (Theme::rollScale1);
        g.drawRect (lasso, 1);
    }
}

// ================= Editar notas =================
namespace
{
    bool sameNotes (const Pattern& a, const Pattern& b)
    {
        if (a.lengthSteps != b.lengthSteps) return false;
        for (int l = 0; l < Pattern::numLayers; ++l)
        {
            const auto &x = a.layer (l), &y = b.layer (l);
            if (x.size() != y.size()) return false;
            for (size_t i = 0; i < x.size(); ++i)
                if (x[i].pitch != y[i].pitch || x[i].start != y[i].start || x[i].length != y[i].length || x[i].velocity != y[i].velocity) return false;
        }
        return true;
    }
}

void PianoRoll::changed()
{
    if (onEditStateChanged) onEditStateChanged();
    repaint();
}

void PianoRoll::refreshFromProcessor()
{
    auto now = proc.getPattern();
    const bool same = variation == proc.getSelectedVariation() && sameNotes (now, pattern);
    pattern = std::move (now);
    variation = proc.getSelectedVariation();
    if (! same)   // es otra melodía: lo seleccionado y lo de deshacer ya no aplica
    {
        drag = Drag::none;
        selection.clear();
        undoStack.clear();
        redoStack.clear();
    }
    changed();
}

void PianoRoll::commit (Pattern before)
{
    if (sameNotes (before, pattern)) return;
    undoStack.push_back (std::move (before));
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
    proc.setPattern (pattern);
    ownVersion = proc.patternVersion.load();
    changed();
}

void PianoRoll::restore (std::vector<Pattern>& from, std::vector<Pattern>& to)
{
    if (from.empty() || drag != Drag::none) return;
    to.push_back (pattern);
    pattern = std::move (from.back());
    from.pop_back();
    selection.clear();
    proc.setPattern (pattern);
    ownVersion = proc.patternVersion.load();
    changed();
}

void PianoRoll::undo() { restore (undoStack, redoStack); }
void PianoRoll::redo() { restore (redoStack, undoStack); }

bool PianoRoll::hasNotes() const
{
    for (int l = 0; l < Pattern::numLayers; ++l)
        if (proc.isLayerOn (l) && ! pattern.layer (l).empty()) return true;
    return false;
}

void PianoRoll::selectAll()
{
    if (drag != Drag::none) return;
    selection.clear();
    for (int l = 0; l < Pattern::numLayers; ++l)
        if (proc.isLayerOn (l))
            for (int i = 0; i < (int) pattern.layer (l).size(); ++i) selection.push_back ({ l, i });
    changed();
}

void PianoRoll::deselect()
{
    if (drag != Drag::none) return;
    selection.clear();
    changed();
}

// Si apagas una capa, sus notas dejan de estar seleccionadas (no se mueve nada que no ves).
void PianoRoll::layersChanged()
{
    selection.erase (std::remove_if (selection.begin(), selection.end(), [this] (Ref r) { return ! proc.isLayerOn (r.layer); }), selection.end());
    if (drag != Drag::lasso) drag = Drag::none;
    changed();
}

// Todo el grupo se mueve junto: si una nota llega a la orilla, se detienen todas (no se deforma la melodía).
void PianoRoll::applyMove (const Pattern& from, double steps, int semitones)
{
    double left = -1.0e9, right = 1.0e9;
    int down = -127, up = 127;
    for (auto r : selection)
    {
        const auto& n = noteOf (from, r);
        left  = juce::jmax (left, -n.start);
        right = juce::jmin (right, from.lengthSteps - (n.start + n.length));
        down  = juce::jmax (down, EscalaLabProcessor::lowestNote - n.pitch);
        up    = juce::jmin (up, EscalaLabProcessor::highestNote - n.pitch);
    }
    steps = juce::jlimit (juce::jmin (0.0, left), juce::jmax (0.0, right), steps);
    semitones = juce::jlimit (juce::jmin (0, down), juce::jmax (0, up), semitones);
    for (auto r : selection)
    {
        const auto& o = noteOf (from, r);
        auto& n = pattern.layer (r.layer)[(size_t) r.index];
        n.start = o.start + steps;
        n.pitch = o.pitch + semitones;
    }
}

void PianoRoll::applyLength (const Pattern& from, double steps, bool leftEdge)
{
    for (auto r : selection)
    {
        const auto& o = noteOf (from, r);
        auto& n = pattern.layer (r.layer)[(size_t) r.index];
        const double shortest = juce::jmin (1.0, o.length), end = o.start + o.length;
        if (leftEdge)
        {
            n.start = juce::jlimit (0.0, juce::jmax (0.0, end - shortest), o.start + steps);
            n.length = end - n.start;
        }
        else
            n.length = juce::jlimit (shortest, juce::jmax (shortest, from.lengthSteps - o.start), o.length + steps);
    }
}

void PianoRoll::nudge (int steps, int semitones)
{
    if (selection.empty() || drag != Drag::none) return;
    auto before = pattern;
    applyMove (before, steps, semitones);
    commit (std::move (before));
}

void PianoRoll::changeLength (double steps)
{
    if (selection.empty() || drag != Drag::none) return;
    auto before = pattern;
    applyLength (before, steps, false);
    commit (std::move (before));
}

void PianoRoll::deleteSelected()
{
    if (selection.empty() || drag != Drag::none) return;
    auto before = pattern;
    std::sort (selection.begin(), selection.end(), [] (Ref a, Ref b) { return a.index > b.index; });
    for (auto r : selection)
    {
        auto& list = pattern.layer (r.layer);
        list.erase (list.begin() + r.index);
    }
    selection.clear();
    commit (std::move (before));
}

void PianoRoll::clearMelody()
{
    if (drag != Drag::none) return;
    auto before = pattern;
    pattern.notes.clear();
    selection.clear();
    commit (std::move (before));
}

bool PianoRoll::handleKey (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    const auto mods = k.getModifiers();
    if (mods.isCommandDown())
    {
        if (code == 'A' || code == 'a') { selectAll(); return true; }
        if (code == 'Z' || code == 'z') { if (mods.isShiftDown()) redo(); else undo(); return true; }
        if (code == 'Y' || code == 'y') { redo(); return true; }
        return false;
    }
    if (selection.empty()) return false;
    const bool shift = mods.isShiftDown();
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) deleteSelected();
    else if (code == juce::KeyPress::escapeKey) deselect();
    else if (code == juce::KeyPress::leftKey)   { if (shift) changeLength (-1.0); else nudge (-1, 0); }
    else if (code == juce::KeyPress::rightKey)  { if (shift) changeLength (1.0);  else nudge (1, 0); }
    else if (code == juce::KeyPress::upKey)     nudge (0, shift ? 12 : 1);
    else if (code == juce::KeyPress::downKey)   nudge (0, shift ? -12 : -1);
    else return false;
    return true;
}

// ================= Mouse =================
PianoRoll::Drag PianoRoll::zoneFor (int x, const MelodyNote& n) const
{
    const float a = xForStep (n.start), b = xForStep (n.start + n.length);
    const float grip = juce::jlimit (2.0f, 8.0f, (b - a) * 0.3f);   // en notas cortitas siempre queda centro para moverlas
    if (x > b - grip) return Drag::right;
    if (x < a + grip && b - a > 14.0f) return Drag::left;
    return Drag::move;
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    Ref r;
    if (e.x >= keyWidth && noteAt (e.getPosition(), r))
        setMouseCursor (zoneFor (e.x, noteOf (pattern, r)) == Drag::move ? juce::MouseCursor::DraggingHandCursor
                                                                         : juce::MouseCursor::LeftRightResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    dragged = false;
    if (e.x < keyWidth)
    {
        if (onPreviewNote) onPreviewNote (pitchForY (e.y));
        return;
    }

    Ref r;
    const bool hit = noteAt (e.getPosition(), r);
    const bool secondClickOfNew = justAdded && e.getNumberOfClicks() > 1;   // doble clic en vacío: que no borre la nota recién puesta
    justAdded = false;

    // Clic derecho (o doble clic) sobre una nota = borrarla
    if (hit && ! secondClickOfNew && (e.mods.isRightButtonDown() || e.getNumberOfClicks() > 1))
    {
        selection = { r };
        deleteSelected();
        return;
    }
    if (e.mods.isRightButtonDown()) return;

    const bool adding = e.mods.isCommandDown() || e.mods.isShiftDown();   // sumar o quitar de la selección
    hadSelection = ! selection.empty();
    dragStartStep = stepForX (e.x);
    dragStartPitch = lastPreviewPitch = pitchForY (e.y);

    if (! hit)
    {
        // En vacío: arrastrar = seleccionar con un cuadro; solo un clic = nota nueva (se decide al soltar)
        drag = Drag::lasso;
        lasso = {};
        lassoBase = adding ? selection : std::vector<Ref>();
        beginDragAutoRepeat (40);
        return;
    }

    if (adding)
    {
        if (isSelected (r)) { selection.erase (std::find (selection.begin(), selection.end(), r)); changed(); return; }
        selection.push_back (r);
    }
    else if (! isSelected (r))
        selection = { r };

    grabbed = r;
    dragOriginal = pattern;
    drag = zoneFor (e.x, noteOf (pattern, r));
    if (onPreviewNote) onPreviewNote (noteOf (pattern, r).pitch);
    beginDragAutoRepeat (40);
    changed();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none) return;
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())   // al llegar a la orilla, la vista se recorre sola
    {
        const auto p = e.getEventRelativeTo (vp).getPosition();
        vp->autoScroll (p.x, p.y, 16, 6);
    }

    if (drag == Drag::lasso)
    {
        if (! dragged && e.getDistanceFromDragStart() < 5) return;
        dragged = true;
        lasso = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition()).getIntersection (getLocalBounds().withTrimmedLeft (keyWidth));
        selection = lassoBase;
        const auto area = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition()).toFloat();
        for (int l = 0; l < Pattern::numLayers; ++l)
            if (proc.isLayerOn (l))
                for (int i = 0; i < (int) pattern.layer (l).size(); ++i)
                    if (area.intersects (noteBounds (pattern.layer (l)[(size_t) i])) && ! isSelected ({ l, i }))
                        selection.push_back ({ l, i });
        changed();
        return;
    }

    const double steps = std::round (stepForX (e.x) - dragStartStep);
    if (drag == Drag::move)
    {
        applyMove (dragOriginal, steps, pitchForY (e.y) - dragStartPitch);
        const int pitch = noteOf (pattern, grabbed).pitch;
        if (pitch != lastPreviewPitch && pitch != noteOf (dragOriginal, grabbed).pitch && onPreviewNote) onPreviewNote (pitch);
        lastPreviewPitch = pitch;
    }
    else
        applyLength (dragOriginal, steps, drag == Drag::left);
    if (! sameNotes (pattern, dragOriginal)) dragged = true;
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent& e)
{
    const auto was = drag;
    drag = Drag::none;
    if (was == Drag::none) return;

    if (was == Drag::lasso)
    {
        lasso = {};
        const bool adding = e.mods.isCommandDown() || e.mods.isShiftDown();
        if (dragged || adding) { changed(); return; }
        if (hadSelection) { deselect(); return; }   // un clic afuera solo suelta lo seleccionado

        auto before = pattern;
        MelodyNote n;   // nota nueva de 1/8 en la melodía
        n.pitch = juce::jlimit (EscalaLabProcessor::lowestNote, EscalaLabProcessor::highestNote, dragStartPitch);
        n.start = juce::jlimit (0.0, pattern.lengthSteps - 1.0, std::floor (dragStartStep));
        n.length = juce::jmin (2.0, pattern.lengthSteps - n.start);
        n.velocity = 100;
        pattern.notes.push_back (n);
        if (! proc.isLayerOn (0)) proc.setLayerOn (0, true);   // que se vea y se oiga
        justAdded = true;
        commit (std::move (before));
        if (onPreviewNote) onPreviewNote (n.pitch);
        return;
    }

    if (dragged) commit (std::move (dragOriginal));
    else if (! (e.mods.isCommandDown() || e.mods.isShiftDown())) selection = { grabbed };   // clic sin mover = quedarse con esa
    changed();
}

// ================= Barra de inicio a fin =================
LoopRuler::Grab LoopRuler::grabAt (int x) const
{
    double a, b;
    const bool part = proc.getLoop (roll.getLengthSteps(), a, b);
    const float xa = roll.xForStep (a), xb = roll.xForStep (b);
    if (std::abs (x - xb) <= 9.0f) return Grab::end;
    if (std::abs (x - xa) <= 9.0f) return Grab::start;
    if (x < PianoRoll::keyWidth) return Grab::none;
    return part && x > xa && x < xb ? Grab::move : Grab::create;
}

double LoopRuler::snapped (double step, const juce::MouseEvent& e) const
{
    const double grid = e.mods.isShiftDown() ? 1.0 : 4.0;   // de tiempo en tiempo; con Shift, más fino
    return juce::jlimit (0.0, (double) roll.getLengthSteps(), std::round (step / grid) * grid);
}

void LoopRuler::apply (double a, double b)
{
    if (a <= 0.0 && b >= roll.getLengthSteps()) proc.clearLoop();
    else proc.setLoop (a, b);
    roll.repaint();
    repaint();
    if (onChange) onChange();
}

void LoopRuler::mouseMove (const juce::MouseEvent& e)
{
    const auto g = grabAt (e.x);
    setMouseCursor (g == Grab::start || g == Grab::end ? juce::MouseCursor::LeftRightResizeCursor
                  : g == Grab::move ? juce::MouseCursor::DraggingHandCursor
                  : g == Grab::create ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void LoopRuler::mouseDown (const juce::MouseEvent& e)
{
    proc.getLoop (roll.getLengthSteps(), startA, startB);
    grab = e.mods.isRightButtonDown() ? Grab::none : grabAt (e.x);
    anchor = roll.stepForX (e.x);
}

void LoopRuler::mouseDrag (const juce::MouseEvent& e)
{
    if (grab == Grab::none || ! e.mouseWasDraggedSinceMouseDown()) return;
    const double least = e.mods.isShiftDown() ? 1.0 : 4.0, L = roll.getLengthSteps();
    const double at = roll.stepForX (e.x), delta = at - anchor;
    if (grab == Grab::start)    apply (juce::jmin (snapped (startA + delta, e), startB - least), startB);
    else if (grab == Grab::end) apply (startA, juce::jmax (snapped (startB + delta, e), startA + least));
    else if (grab == Grab::move)
    {
        const double a = juce::jlimit (0.0, L - (startB - startA), snapped (startA + delta, e));
        apply (a, a + startB - startA);
    }
    else
    {
        const double from = snapped (anchor, e), to = snapped (at, e);
        if (std::abs (to - from) >= least) apply (juce::jmin (from, to), juce::jmax (from, to));
    }
}

void LoopRuler::mouseDoubleClick (const juce::MouseEvent&) { apply (0.0, roll.getLengthSteps()); }

void LoopRuler::paint (juce::Graphics& g)
{
    const int L = roll.getLengthSteps(), h = getHeight();
    const float right = roll.xForStep (L);
    g.setColour (Theme::rulerBg);
    g.fillRect (0.0f, 0.0f, right, (float) h);

    double a, b;
    const bool part = proc.getLoop (L, a, b);
    const float xa = roll.xForStep (a), xb = roll.xForStep (b);
    const juce::Rectangle<float> bar (xa, 3.0f, xb - xa, h - 6.0f);
    g.setColour (part ? Theme::loop : Theme::loop.withAlpha (0.35f));
    g.fillRoundedRectangle (bar, 4.0f);

    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    for (int s = 0; s < L; s += 4)
    {
        const float x = roll.xForStep (s);
        const bool barStart = s % 16 == 0;
        g.setColour (Theme::rollText.withAlpha (barStart ? 0.6f : 0.25f));
        g.drawVerticalLine ((int) x, barStart ? 0.0f : h - 6.0f, (float) h);
        if (barStart && (L <= 128 || s % 32 == 0))
        {
            g.setColour (Theme::rollText);
            g.drawText (juce::String (s / 16 + 1), (int) x + 13, 0, 30, h, juce::Justification::centredLeft);
        }
    }
    // agarraderas de inicio y fin
    for (auto handle : { juce::Rectangle<float> (xa, 1.0f, 9.0f, h - 2.0f), juce::Rectangle<float> (xb - 9.0f, 1.0f, 9.0f, h - 2.0f) })
    {
        g.setColour (Theme::loopHandle);
        g.fillRoundedRectangle (handle, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillRect (handle.withSizeKeepingCentre (1.5f, h * 0.4f));
    }
    g.setColour (Theme::rollText);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("Repetir", 0, 0, PianoRoll::keyWidth - 12, h, juce::Justification::centredRight);
}
