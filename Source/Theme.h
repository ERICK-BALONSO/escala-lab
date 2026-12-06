#pragma once
#include <juce_graphics/juce_graphics.h>

// Colores del plugin. Escala 1 = azul, Escala 2 = naranja, las dos = verde, tónica = morado.
namespace Theme
{
    inline const juce::Colour bg         { 0xff15171c };
    inline const juce::Colour panel      { 0xff1f232b };
    inline const juce::Colour text       { 0xffe6e9ef };
    inline const juce::Colour textDim    { 0xff8a93a3 };

    inline const juce::Colour rollBg     { 0xff1a1d23 };
    inline const juce::Colour rowOut     { 0xff1a1d23 };
    inline const juce::Colour rowScale1  { 0xff1f3550 };
    inline const juce::Colour rowScale2  { 0xff4a3220 };
    inline const juce::Colour rowBoth    { 0xff234530 };
    inline const juce::Colour rowRoot    { 0xff40306a };

    inline const juce::Colour accent1    { 0xff4aa3ff };
    inline const juce::Colour accent2    { 0xffff9a3c };
    inline const juce::Colour accentBoth { 0xff4fd18b };
    inline const juce::Colour accentRoot { 0xffb48cff };

    inline const juce::Colour gridLine   { 0xff252a33 };
    inline const juce::Colour beatLine   { 0xff333a46 };
    inline const juce::Colour barLine    { 0xff5a6478 };

    inline const juce::Colour note       { 0xff5ce1e6 };
    inline const juce::Colour noteOut    { 0xffff5c7a };
    inline const juce::Colour playhead   { 0xffffe066 };
}
