#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Diseño negro estilo "Liquid Glass": fondo casi negro con luces de color difusas,
// y paneles de vidrio translúcido con brillo arriba y borde fino.
// Escala 1 = azul, Escala 2 = naranja, las dos = verde, tónica = morado.
namespace Theme
{
    inline const juce::Colour bg         { 0xff050608 };
    inline const juce::Colour panel      { 0xff101217 };
    inline const juce::Colour text       { 0xfff2f4f8 };
    inline const juce::Colour textDim    { 0xff8c93a1 };

    inline const juce::Colour rollBg     { 0xff08090c };
    inline const juce::Colour rowOut     { 0xff08090c };
    inline const juce::Colour rowScale1  { 0xff0f1b2b };
    inline const juce::Colour rowScale2  { 0xff241a10 };
    inline const juce::Colour rowBoth    { 0xff0f2219 };
    inline const juce::Colour rowRoot    { 0xff1f1838 };

    inline const juce::Colour accent1    { 0xff5aaeff };
    inline const juce::Colour accent2    { 0xffffa451 };
    inline const juce::Colour accentBoth { 0xff5ce0a0 };
    inline const juce::Colour accentRoot { 0xffb894ff };

    inline const juce::Colour gridLine   { 0xff111319 };
    inline const juce::Colour beatLine   { 0xff1c2029 };
    inline const juce::Colour barLine    { 0xff3a4152 };

    inline const juce::Colour note       { 0xff6ee7f0 };
    inline const juce::Colour noteOut    { 0xffff6584 };
    inline const juce::Colour playhead   { 0xffffe680 };

    // Panel de vidrio: relleno translúcido + brillo superior + borde luminoso.
    inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius,
                           juce::Colour tint = juce::Colours::white, float strength = 1.0f)
    {
        // sombra suave debajo
        g.setColour (juce::Colours::black.withAlpha (0.35f * strength));
        g.fillRoundedRectangle (r.translated (0.0f, 3.0f).expanded (1.0f), radius + 1.0f);

        // cuerpo del vidrio
        juce::ColourGradient body (tint.withAlpha (0.10f * strength), r.getX(), r.getY(),
                                   tint.withAlpha (0.035f * strength), r.getX(), r.getBottom(), false);
        g.setGradientFill (body);
        g.fillRoundedRectangle (r, radius);

        // reflejo en la mitad de arriba
        auto top = r.withHeight (juce::jmin (r.getHeight() * 0.5f, 40.0f)).reduced (1.0f, 1.0f);
        juce::ColourGradient shine (juce::Colours::white.withAlpha (0.09f * strength), top.getX(), top.getY(),
                                    juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false);
        g.setGradientFill (shine);
        g.fillRoundedRectangle (top, radius - 1.0f);

        // borde: más brillante arriba, se desvanece abajo
        juce::ColourGradient edge (juce::Colours::white.withAlpha (0.28f * strength), r.getX(), r.getY(),
                                   juce::Colours::white.withAlpha (0.04f * strength), r.getX(), r.getBottom(), false);
        g.setGradientFill (edge);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    // Luz de color difusa para el fondo (lo que se "ve a través" del vidrio).
    inline void drawGlow (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col)
    {
        juce::ColourGradient grad (col, c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
    }

    class GlassLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        GlassLookAndFeel()
        {
            setColour (juce::ComboBox::textColourId, text);
            setColour (juce::ComboBox::arrowColourId, textDim);
            setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xf0101217));
            setColour (juce::PopupMenu::textColourId, text);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, accentRoot.withAlpha (0.35f));
            setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
            setColour (juce::TextButton::textColourOffId, text);
            setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            setColour (juce::Slider::textBoxTextColourId, text);
            setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::white.withAlpha (0.15f));
            setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::white.withAlpha (0.04f));
            setColour (juce::ScrollBar::thumbColourId, juce::Colours::white.withAlpha (0.25f));
            setColour (juce::ResizableWindow::backgroundColourId, bg);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                   bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.5f);
            const bool on = b.getToggleState();
            const auto tint = b.findColour (juce::TextButton::buttonOnColourId);
            const auto base = b.findColour (juce::TextButton::buttonColourId);
            const bool tinted = b.getProperties().contains ("glassTint");

            if (on || tinted)
            {
                const auto c = on ? tint : base;
                drawGlow (g, r.getCentre(), r.getWidth() * 0.6f, c.withAlpha (on ? 0.28f : 0.22f));
                drawGlass (g, r, r.getHeight() * 0.32f, c, on ? 3.2f : 3.0f);
            }
            else
                drawGlass (g, r, r.getHeight() * 0.32f, juce::Colours::white, 1.0f);

            if (over || down)
            {
                g.setColour (juce::Colours::white.withAlpha (down ? 0.10f : 0.05f));
                g.fillRoundedRectangle (r, r.getHeight() * 0.32f);
            }
        }

        juce::Font getTextButtonFont (juce::TextButton&, int h) override
        {
            return juce::Font (juce::FontOptions (juce::jmin (15.0f, h * 0.42f), juce::Font::bold));
        }

        void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
        {
            auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
            drawGlass (g, r, 8.0f, juce::Colours::white, box.isMouseOver (true) ? 1.4f : 1.0f);

            juce::Path arrow;
            const float ax = w - 20.0f, ay = h * 0.5f;
            arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
            arrow.lineTo (ax, ay + 2.5f);
            arrow.lineTo (ax + 4.0f, ay - 2.0f);
            g.setColour (textDim);
            g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
        {
            g.fillAll (juce::Colour (0xf20b0c10));
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.drawRect (0, 0, w, h);
        }

        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                               juce::Slider::SliderStyle, juce::Slider& s) override
        {
            const float cy = y + h * 0.5f;
            auto track = juce::Rectangle<float> ((float) x, cy - 2.5f, (float) w, 5.0f);
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillRoundedRectangle (track, 2.5f);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawRoundedRectangle (track, 2.5f, 0.8f);

            const auto c = s.findColour (juce::Slider::thumbColourId);
            auto fill = track.withRight (pos);
            juce::ColourGradient grad (c.withAlpha (0.35f), fill.getX(), cy, c, fill.getRight(), cy, false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fill, 2.5f);

            // perilla de vidrio con brillo de color
            drawGlow (g, { pos, cy }, 14.0f, c.withAlpha (0.35f));
            auto knob = juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ pos, cy });
            drawGlass (g, knob, 8.0f, c, 2.5f);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.fillEllipse (knob.reduced (5.0f));
        }

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            const float h = (float) b.getHeight();
            auto pill = juce::Rectangle<float> (2.0f, h * 0.5f - 9.0f, 34.0f, 18.0f);
            const bool on = b.getToggleState();
            const auto c = b.findColour (juce::ToggleButton::tickColourId);
            if (on) drawGlow (g, pill.getCentre(), 26.0f, c.withAlpha (0.25f));
            drawGlass (g, pill, 9.0f, on ? c : juce::Colours::white, on ? 2.5f : (over ? 1.4f : 1.0f));
            auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? pill.getRight() - 9.0f : pill.getX() + 9.0f, pill.getCentreY() });
            g.setColour (on ? juce::Colours::white : juce::Colours::white.withAlpha (0.6f));
            g.fillEllipse (knob);

            g.setColour (b.findColour (juce::ToggleButton::textColourId));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (b.getButtonText(), 44, 0, b.getWidth() - 44, b.getHeight(), juce::Justification::centredLeft);
        }
    };
}
