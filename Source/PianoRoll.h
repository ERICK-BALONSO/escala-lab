#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// Piano roll horizontal, blanco mate: el tiempo va de izquierda a derecha y cada fila es una nota.
// Las filas que pertenecen a la escala se pintan de color.
// Las notas de todas las capas prendidas se pueden mover, alargar y acortar: una, varias o todas.
class PianoRoll : public juce::Component
{
public:
    static constexpr int keyWidth = 84;
    static constexpr int rowHeight = 16;

    explicit PianoRoll (EscalaLabProcessor& p);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    int getTotalHeight() const { return (EscalaLabProcessor::highestNote - EscalaLabProcessor::lowestNote + 1) * rowHeight; }
    int yForPitch (int pitch) const { return (EscalaLabProcessor::highestNote - pitch) * rowHeight; }
    float xForStep (double step) const { return (float) (keyWidth + step * stepWidth()); }
    double stepForX (double x) const { return (x - keyWidth) / stepWidth(); }
    double getPlayhead() const { return playhead; }
    int getLengthSteps() const { return pattern.lengthSteps; }
    void refreshFromProcessor();
    void setPlayhead (double steps) { if (steps != playhead) { playhead = steps; repaint(); } }

    // ---- Editar lo seleccionado (botones y teclado) ----
    void selectAll();
    void deselect();
    void layersChanged();
    int getNumSelected() const { return (int) selection.size(); }
    bool hasNotes() const;
    void nudge (int steps, int semitones);
    void changeLength (double steps);
    void deleteSelected();
    void clearMelody();
    void copySelected();
    void cutSelected();
    void paste();
    bool canPaste() const { return ! clipboard.empty(); }
    void undo();
    void redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    bool handleKey (const juce::KeyPress&);
    int getOwnVersion() const { return ownVersion; }   // versión de la melodía que dejó la última edición hecha aquí

    std::function<void (int pitch)> onPreviewNote;
    std::function<void()> onEditStateChanged;          // cambió la selección o lo que se puede deshacer

private:
    struct Ref { int layer = 0, index = 0; bool operator== (const Ref& o) const { return layer == o.layer && index == o.index; } };
    enum class Drag { none, move, right, left, lasso };

    int pitchForY (int y) const { return EscalaLabProcessor::highestNote - (int) std::floor (y / (double) rowHeight); }
    double stepWidth() const;
    juce::Rectangle<float> noteBounds (const MelodyNote&) const;
    bool noteAt (juce::Point<int> pos, Ref& found) const;
    Drag zoneFor (int x, const MelodyNote&) const;
    const MelodyNote& noteOf (const Pattern& p, Ref r) const { return p.layer (r.layer)[(size_t) r.index]; }
    bool isSelected (Ref r) const { return std::find (selection.begin(), selection.end(), r) != selection.end(); }

    // Cambian la selección partiendo siempre de cómo estaba antes ("from")
    void applyMove (const Pattern& from, double steps, int semitones);
    void applyLength (const Pattern& from, double steps, bool leftEdge);
    void commit (Pattern before);
    void restore (std::vector<Pattern>& from, std::vector<Pattern>& to);
    void changed();

    EscalaLabProcessor& proc;
    Pattern pattern;
    int variation = -1, ownVersion = -1;
    double playhead = -1.0;
    std::vector<Ref> selection;
    std::vector<Pattern> undoStack, redoStack;
    double lastLength = 2.0;      // tamaño de la última nota que tocaste
    struct Copied { int layer; MelodyNote note; };
    std::vector<Copied> clipboard;
    double clipStart = 0.0, clipSpan = 4.0, pasteAt = 0.0;

    // Fondo (filas, teclado y rejilla) guardado como imagen: solo se redibuja si algo cambia.
    void renderBackground (juce::Graphics& g);
    juce::Image bgCache;
    juce::String bgKey;

    // Lo que se está arrastrando
    Drag drag = Drag::none;
    Pattern dragOriginal;
    Ref grabbed;
    std::vector<Ref> lassoBase;
    juce::Rectangle<int> lasso;
    double dragStartStep = 0.0;
    int dragStartPitch = 0, lastPreviewPitch = -1;
    bool dragged = false, hadSelection = false, justAdded = false;
};

// Arriba del piano roll: la barra que marca qué parte se repite y, debajo, la línea de tiempo por donde corre la música.
class LoopRuler : public juce::Component, public juce::SettableTooltipClient
{
public:
    LoopRuler (EscalaLabProcessor& p, PianoRoll& r) : proc (p), roll (r) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    std::function<void()> onChange;

private:
    enum class Grab { none, start, end, move, create, time };
    static constexpr int loopLane = 20;
    Grab grabAt (juce::Point<int> pos) const;
    void changed();
    double snapped (double step, const juce::MouseEvent& e) const;
    void apply (double a, double b);
    EscalaLabProcessor& proc;
    PianoRoll& roll;
    Grab grab = Grab::none;
    double anchor = 0.0, startA = 0.0, startB = 0.0;
};
