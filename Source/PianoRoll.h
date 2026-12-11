#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// Piano roll horizontal: el tiempo va de izquierda a derecha y cada fila es una nota.
// Las filas que pertenecen a la escala se pintan de color.
class PianoRoll : public juce::Component
{
public:
    static constexpr int keyWidth = 64;
    static constexpr int rowHeight = 14;

    explicit PianoRoll (EscalaLabProcessor& p);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    int getTotalHeight() const { return (EscalaLabProcessor::highestNote - EscalaLabProcessor::lowestNote + 1) * rowHeight; }
    int yForPitch (int pitch) const { return (EscalaLabProcessor::highestNote - pitch) * rowHeight; }
    void refreshFromProcessor();
    bool showChords = true;
    void setPlayhead (double steps) { if (steps != playhead) { playhead = steps; repaint(); } }

    std::function<void (int pitch)> onPreviewNote;

private:
    int pitchForY (int y) const { return EscalaLabProcessor::highestNote - y / rowHeight; }
    double stepWidth() const;
    int noteAt (juce::Point<int> pos) const;

    EscalaLabProcessor& proc;
    Pattern pattern;
    double playhead = -1.0;

    // Fondo (filas, teclado y rejilla) guardado como imagen: solo se redibuja si algo cambia.
    void renderBackground (juce::Graphics& g);
    juce::Image bgCache;
    juce::String bgKey;

    int dragIndex = -1;
    bool resizing = false;
    double dragStartStep = 0.0;
    MelodyNote dragOriginal;
};
