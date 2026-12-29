#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Diseño negro con vidrio y bordes verde neón (estilo de Erick).
// Escala 1 = azul, Escala 2 = naranja, las dos = verde, tónica = morado.
namespace Theme
{
    inline const juce::Colour bg         { 0xff050706 };
    inline const juce::Colour panel      { 0xff0d110f };
    inline const juce::Colour text       { 0xfff0f4f1 };
    inline const juce::Colour textDim    { 0xff8a948e };

    inline const juce::Colour neon       { 0xff3cff6a };   // verde principal
    inline const juce::Colour neonDark   { 0xff17a83a };

    // Piano roll blanco mate: colores planos, sin brillos
    inline const juce::Colour rollBg     { 0xfff6f6f3 };
    inline const juce::Colour rowOut     { 0xffe7e7e3 };   // fuera de la escala: gris
    inline const juce::Colour rowScale1  { 0xfffafaf8 };
    inline const juce::Colour rowScale2  { 0xfffdf0e0 };
    inline const juce::Colour rowBoth    { 0xffe8f6ea };
    inline const juce::Colour rowRoot    { 0xffebe4fb };
    inline const juce::Colour rollText   { 0xff23272a };
    inline const juce::Colour keyWhite   { 0xffffffff };
    inline const juce::Colour keyBlack   { 0xff33383b };
    inline const juce::Colour rollScale1 { 0xff2f7fd6 };
    inline const juce::Colour rollScale2 { 0xffe08a2e };
    inline const juce::Colour rollBoth   { 0xff2fa653 };
    inline const juce::Colour rollRoot   { 0xff7a56d8 };
    inline const juce::Colour rollNoteOut{ 0xffdc3f5f };
    inline const juce::Colour rollPlayhead { 0xffd81e3a };
    inline const juce::Colour rollShade  { 0x8c8b908d };   // lo que no se repite
    inline const juce::Colour rulerBg    { 0xffd5d8d4 };
    inline const juce::Colour loop       { 0xff4fd873 };
    inline const juce::Colour loopHandle { 0xff128a36 };
    inline juce::Colour rollLayer (int i)
    {
        static const juce::Colour c[] = { juce::Colour (0xff1789a6), juce::Colour (0xff2fa653), juce::Colour (0xffe08a2e), juce::Colour (0xffd23fa6) };
        return c[juce::jlimit (0, 3, i)];
    }

    inline const juce::Colour accent1    { 0xff4aa8ff };
    inline const juce::Colour accent2    { 0xffffa451 };
    inline const juce::Colour accentBoth { 0xff3cff6a };
    inline const juce::Colour accentRoot { 0xffa98bff };

    inline const juce::Colour gridLine   { 0xffdcdcd8 };
    inline const juce::Colour beatLine   { 0xffbfc2be };
    inline const juce::Colour barLine    { 0xff7c827e };

    inline const juce::Colour note       { 0xff6ee7f0 };
    inline const juce::Colour noteRoot   { 0xffa98bff };
    inline const juce::Colour noteOut    { 0xffff6584 };
    inline const juce::Colour playhead   { 0xffffe680 };
    // colores de las capas: melodía, acordes, bajo, arpegio
    inline juce::Colour layer (int i)
    {
        static const juce::Colour c[] = { juce::Colour (0xff6ee7f0), juce::Colour (0xff3cff6a), juce::Colour (0xffff9f43), juce::Colour (0xffff5fd2) };
        return c[juce::jlimit (0, 3, i)];
    }

    // Vidrio: relleno translúcido + reflejo arriba + borde fino.
    inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius,
                           juce::Colour tint = juce::Colours::white, float strength = 1.0f)
    {
        g.setColour (juce::Colours::black.withAlpha (0.4f * juce::jmin (1.0f, strength)));
        g.fillRoundedRectangle (r.translated (0.0f, 2.5f).expanded (1.0f), radius + 1.0f);

        juce::ColourGradient body (tint.withAlpha (juce::jmin (1.0f, 0.10f * strength)), r.getX(), r.getY(),
                                   tint.withAlpha (juce::jmin (1.0f, 0.035f * strength)), r.getX(), r.getBottom(), false);
        g.setGradientFill (body);
        g.fillRoundedRectangle (r, radius);

        auto top = r.withHeight (juce::jmin (r.getHeight() * 0.5f, 40.0f)).reduced (1.0f, 1.0f);
        juce::ColourGradient shine (juce::Colours::white.withAlpha (0.10f), top.getX(), top.getY(),
                                    juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false);
        g.setGradientFill (shine);
        g.fillRoundedRectangle (top, juce::jmax (1.0f, radius - 1.0f));

        juce::ColourGradient edge (juce::Colours::white.withAlpha (0.26f), r.getX(), r.getY(),
                                   juce::Colours::white.withAlpha (0.04f), r.getX(), r.getBottom(), false);
        g.setGradientFill (edge);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    // Luz de color difusa.
    inline void drawGlow (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col)
    {
        juce::ColourGradient grad (col, c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
    }

    // Borde que brilla (resplandor de neón alrededor de un rectángulo redondeado).
    inline void drawNeonRim (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c, float intensity = 1.0f)
    {
        for (int i = 4; i >= 1; --i)
        {
            g.setColour (c.withAlpha (0.045f * intensity * (5 - i)));
            g.drawRoundedRectangle (r.expanded ((float) i * 1.6f), radius + i * 1.6f, 2.2f);
        }
        g.setColour (c.withAlpha (juce::jmin (1.0f, 0.85f * intensity)));
        g.drawRoundedRectangle (r, radius, 1.6f);
        g.setColour (juce::Colours::white.withAlpha (0.35f * intensity));
        g.drawLine (r.getX() + radius, r.getY() + 0.5f, r.getRight() - radius, r.getY() + 0.5f, 0.8f);
    }

    // Panel principal: vidrio oscuro con borde verde neón y un reflejo diagonal.
    inline void drawNeonPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius, float intensity = 1.0f)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (r.translated (0, 3), radius);
        juce::ColourGradient body (juce::Colour (0xff121815), r.getX(), r.getY(), juce::Colour (0xff070a08), r.getX(), r.getBottom(), false);
        g.setGradientFill (body);
        g.fillRoundedRectangle (r, radius);

        juce::Path sheen;
        sheen.startNewSubPath (r.getX() + r.getWidth() * 0.42f, r.getY());
        sheen.lineTo (r.getX() + r.getWidth() * 0.62f, r.getY());
        sheen.lineTo (r.getX() + r.getWidth() * 0.80f, r.getY() + r.getHeight() * 0.55f);
        sheen.lineTo (r.getX() + r.getWidth() * 0.60f, r.getY() + r.getHeight() * 0.55f);
        sheen.closeSubPath();
        g.saveState();
        juce::Path clip; clip.addRoundedRectangle (r, radius);
        g.reduceClipRegion (clip);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.045f), r.getX() + r.getWidth() * 0.5f, r.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), r.getX() + r.getWidth() * 0.7f, r.getY() + r.getHeight() * 0.55f, false));
        g.fillPath (sheen);
        g.restoreState();

        drawNeonRim (g, r, radius, neon, intensity);
    }

    // Botón píldora oscuro y brillante. on = relleno verde.
    inline void drawPill (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool on, bool hover, bool down,
                          juce::Colour onColour = neon)
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (r.translated (0, 2.5f), radius);

        if (on)
        {
            drawGlow (g, r.getCentre(), r.getWidth() * 0.75f, onColour.withAlpha (0.28f));
            g.setGradientFill (juce::ColourGradient (onColour.brighter (0.25f), r.getX(), r.getY(),
                                                     onColour.darker (0.55f), r.getX(), r.getBottom(), false));
        }
        else
            g.setGradientFill (juce::ColourGradient (juce::Colour (down ? 0xff101412 : 0xff252b28), r.getX(), r.getY(),
                                                     juce::Colour (0xff0a0d0b), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);

        auto top = r.reduced (2.0f, 1.5f).withHeight (r.getHeight() * 0.45f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (on ? 0.45f : 0.16f), top.getX(), top.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false));
        g.fillRoundedRectangle (top, radius * 0.8f);

        const auto rim = on ? onColour.brighter (0.4f) : neon;
        g.setColour (rim.withAlpha (on ? 0.9f : (hover ? 0.65f : 0.32f)));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.2f);
        if (! on && hover)
        {
            g.setColour (neon.withAlpha (0.12f));
            g.drawRoundedRectangle (r.expanded (1.5f), radius + 1.5f, 2.0f);
        }
    }

    // Botón de reproducir: triángulo cuando está quieto, dos rayas verticales mientras suena.
    class PlayButton : public juce::TextButton
    {
    public:
        PlayButton() { setTitle ("Reproducir o pausar"); }
        void setPlaying (bool p) { if (p != playing) { playing = p; repaint(); } }
        bool isPlaying() const { return playing; }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            drawPill (g, r, juce::jmin (r.getHeight() * 0.42f, 14.0f), playing, over, down, findColour (buttonOnColourId));
            const float s = r.getHeight() * 0.46f;
            const auto box = juce::Rectangle<float> (s, s).withCentre (r.getCentre());
            juce::Path icon;
            if (playing)
            {
                icon.addRoundedRectangle (box.getX(), box.getY(), s * 0.32f, s, 1.5f);
                icon.addRoundedRectangle (box.getRight() - s * 0.32f, box.getY(), s * 0.32f, s, 1.5f);
            }
            else icon.addTriangle (box.getX() + s * 0.08f, box.getY(), box.getX() + s * 0.08f, box.getBottom(), box.getRight() + s * 0.08f, box.getCentreY());
            g.setColour (playing ? juce::Colours::black : neon);
            g.fillPath (icon);
        }
    private:
        bool playing = false;
    };

    class GlassLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        GlassLookAndFeel()
        {
            setColour (juce::ComboBox::textColourId, text);
            setColour (juce::ComboBox::arrowColourId, textDim);
            setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xf20b0f0d));
            setColour (juce::PopupMenu::textColourId, text);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, accentRoot.withAlpha (0.45f));
            setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
            setColour (juce::TextButton::textColourOffId, text);
            setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            setColour (juce::Slider::textBoxTextColourId, text);
            setColour (juce::Slider::textBoxOutlineColourId, neon.withAlpha (0.35f));
            setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::black.withAlpha (0.4f));
            setColour (juce::ScrollBar::thumbColourId, juce::Colours::white.withAlpha (0.25f));
            setColour (juce::ResizableWindow::backgroundColourId, bg);
            setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xf0101412));
            setColour (juce::TooltipWindow::textColourId, text);
            setColour (juce::TooltipWindow::outlineColourId, neon.withAlpha (0.5f));
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (3.0f);
            drawPill (g, r, juce::jmin (r.getHeight() * 0.42f, 14.0f), b.getToggleState(), over, down,
                      b.findColour (juce::TextButton::buttonOnColourId));
        }

        juce::Font getTextButtonFont (juce::TextButton&, int h) override
        {
            return juce::Font (juce::FontOptions (juce::jmin (15.0f, h * 0.42f), juce::Font::bold));
        }

        void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
        {
            auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.5f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c221f), 0, 0, juce::Colour (0xff0b0e0c), 0, (float) h, false));
            g.fillRoundedRectangle (r, 7.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.09f), 0, 0, juce::Colours::white.withAlpha (0.0f), 0, h * 0.5f, false));
            g.fillRoundedRectangle (r.withHeight (h * 0.5f), 7.0f);
            g.setColour (neon.withAlpha (box.isMouseOver (true) ? 0.6f : 0.3f));
            g.drawRoundedRectangle (r, 7.0f, 1.1f);

            juce::Path arrow;
            const float ax = w - 20.0f, ay = h * 0.5f;
            arrow.startNewSubPath (ax - 5.0f, ay - 2.5f);
            arrow.lineTo (ax, ay + 2.5f);
            arrow.lineTo (ax + 5.0f, ay - 2.5f);
            g.setColour (text.withAlpha (0.8f));
            g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
        {
            g.fillAll (juce::Colour (0xf50a0d0b));
            g.setColour (neon.withAlpha (0.7f));
            g.drawRoundedRectangle (1.0f, 1.0f, w - 2.0f, h - 2.0f, 8.0f, 1.5f);
        }

        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                               juce::Slider::SliderStyle, juce::Slider& s) override
        {
            const float cy = y + h * 0.5f;
            auto track = juce::Rectangle<float> ((float) x, cy - 2.5f, (float) w, 5.0f);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.fillRoundedRectangle (track, 2.5f);

            const auto c = s.isEnabled() ? neon : textDim;
            auto fill = track.withRight (pos);
            g.setColour (c.withAlpha (0.25f));
            g.fillRoundedRectangle (fill.expanded (0, 2.0f), 4.0f);
            g.setGradientFill (juce::ColourGradient (c.darker (0.3f), fill.getX(), cy, c, fill.getRight(), cy, false));
            g.fillRoundedRectangle (fill, 2.5f);

            auto knob = juce::Rectangle<float> (15.0f, 15.0f).withCentre ({ pos, cy });
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillEllipse (knob.translated (0, 1.5f));
            g.setGradientFill (juce::ColourGradient (juce::Colours::white, knob.getX(), knob.getY(), juce::Colour (0xffb8c0bb), knob.getX(), knob.getBottom(), false));
            g.fillEllipse (knob);
            g.setColour (juce::Colour (0xff1a1f1c));
            g.fillEllipse (knob.reduced (4.5f));
        }

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            const float h = (float) b.getHeight();
            auto pill = juce::Rectangle<float> (2.0f, h * 0.5f - 9.0f, 36.0f, 18.0f);
            const bool on = b.getToggleState();
            if (on)
            {
                drawGlow (g, pill.getCentre(), 26.0f, neon.withAlpha (0.25f));
                g.setGradientFill (juce::ColourGradient (neon.brighter (0.1f), pill.getX(), pill.getY(), neonDark, pill.getX(), pill.getBottom(), false));
            }
            else
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a302d), pill.getX(), pill.getY(), juce::Colour (0xff121513), pill.getX(), pill.getBottom(), false));
            g.fillRoundedRectangle (pill, 9.0f);
            g.setColour (on ? neon : juce::Colours::white.withAlpha (over ? 0.35f : 0.2f));
            g.drawRoundedRectangle (pill, 9.0f, 1.0f);
            auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? pill.getRight() - 9.0f : pill.getX() + 9.0f, pill.getCentreY() });
            g.setColour (juce::Colours::white.withAlpha (on ? 1.0f : 0.7f));
            g.fillEllipse (knob);

            g.setColour (b.findColour (juce::ToggleButton::textColourId));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (b.getButtonText(), 46, 0, b.getWidth() - 46, b.getHeight(), juce::Justification::centredLeft);
        }
    };
}
