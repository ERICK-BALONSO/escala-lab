#include "PianoRoll.h"
#include "Theme.h"

PianoRoll::PianoRoll (EscalaLabProcessor& p) : proc (p)
{
    refreshFromProcessor();
}

void PianoRoll::refreshFromProcessor()
{
    pattern = proc.getPattern();
    repaint();
}

double PianoRoll::stepWidth() const
{
    return (getWidth() - keyWidth) / (double) juce::jmax (1, pattern.lengthSteps);
}

int PianoRoll::noteAt (juce::Point<int> pos) const
{
    const int pitch = pitchForY (pos.y);
    const double step = (pos.x - keyWidth) / stepWidth();
    for (int i = (int) pattern.notes.size() - 1; i >= 0; --i)
    {
        const auto& n = pattern.notes[(size_t) i];
        if (n.pitch == pitch && step >= n.start && step < n.start + n.length)
            return i;
    }
    return -1;
}

void PianoRoll::paint (juce::Graphics& g)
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

        // ---- Teclado a la izquierda ----
        const bool black = juce::MidiMessage::isMidiNoteBlack (pitch);
        g.setColour (black ? juce::Colour (0xff222831) : juce::Colour (0xffe8e8e8));
        g.fillRect (0, y, keyWidth - 6, rowHeight - 1);

        // marquita de color en la tecla si está en la escala
        if (in1 || in2)
        {
            g.setColour (isRoot ? Theme::accentRoot : (in1 && in2 ? Theme::accentBoth : (in1 ? Theme::accent1 : Theme::accent2)));
            g.fillRect (keyWidth - 6, y, 6, rowHeight - 1);
        }

        if (pc == 0 || isRoot)
        {
            g.setColour (black ? juce::Colours::white : juce::Colours::black);
            g.setFont (juce::FontOptions (10.0f, isRoot ? juce::Font::bold : juce::Font::plain));
            g.drawText (Scales::shortNoteName (pitch), 3, y, keyWidth - 10, rowHeight, juce::Justification::centredLeft);
        }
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

    // ---- Notas ----
    for (const auto& n : pattern.notes)
    {
        const bool inScale = m1[(size_t) (n.pitch % 12)] || m2[(size_t) (n.pitch % 12)];
        juce::Rectangle<float> r ((float) (keyWidth + n.start * sw) + 1.0f, (float) yForPitch (n.pitch) + 1.0f,
                                  (float) (n.length * sw) - 2.0f, (float) rowHeight - 3.0f);
        g.setColour ((inScale ? Theme::note : Theme::noteOut).withMultipliedBrightness (0.6f + n.velocity / 320.0f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    // ---- Línea de reproducción ----
    if (playhead >= 0.0)
    {
        g.setColour (Theme::playhead);
        g.fillRect ((float) (keyWidth + playhead * sw), 0.0f, 2.0f, (float) getHeight());
    }
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    const int i = noteAt (e.getPosition());
    if (i >= 0)
    {
        const auto& n = pattern.notes[(size_t) i];
        const double endX = keyWidth + (n.start + n.length) * stepWidth();
        setMouseCursor (e.x > endX - 6 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    if (e.x < keyWidth)
    {
        if (onPreviewNote) onPreviewNote (pitchForY (e.y));
        return;
    }

    const int i = noteAt (e.getPosition());
    const double step = (e.x - keyWidth) / stepWidth();

    // Clic derecho (o doble clic) sobre una nota = borrarla
    if (i >= 0 && (e.mods.isRightButtonDown() || e.getNumberOfClicks() > 1))
    {
        pattern.notes.erase (pattern.notes.begin() + i);
        proc.setPattern (pattern);
        dragIndex = -1;
        repaint();
        return;
    }

    if (i >= 0)
    {
        dragIndex = i;
        dragOriginal = pattern.notes[(size_t) i];
        const double endX = keyWidth + (dragOriginal.start + dragOriginal.length) * stepWidth();
        resizing = e.x > endX - 6;
    }
    else if (! e.mods.isRightButtonDown())
    {
        // Clic en un espacio vacío = nueva nota de 1/8
        MelodyNote n;
        n.pitch = pitchForY (e.y);
        n.start = std::floor (step);
        n.length = 2.0;
        n.velocity = 100;
        pattern.notes.push_back (n);
        dragIndex = (int) pattern.notes.size() - 1;
        dragOriginal = n;
        resizing = false;
        if (onPreviewNote) onPreviewNote (n.pitch);
    }
    dragStartStep = step;
    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (dragIndex < 0 || dragIndex >= (int) pattern.notes.size()) return;
    auto& n = pattern.notes[(size_t) dragIndex];
    const double step = (e.x - keyWidth) / stepWidth();
    const double delta = std::round (step - dragStartStep);

    if (resizing)
        n.length = juce::jlimit (1.0, (double) pattern.lengthSteps - n.start, dragOriginal.length + delta);
    else
    {
        n.start = juce::jlimit (0.0, pattern.lengthSteps - n.length, dragOriginal.start + delta);
        const int newPitch = juce::jlimit (EscalaLabProcessor::lowestNote, EscalaLabProcessor::highestNote, pitchForY (e.y));
        if (newPitch != n.pitch && onPreviewNote) onPreviewNote (newPitch);
        n.pitch = newPitch;
    }
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    if (dragIndex >= 0)
        proc.setPattern (pattern);
    dragIndex = -1;
}
