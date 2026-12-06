#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

// Escalas musicales explicadas de forma sencilla.
// Cada escala es una lista de "saltos" en semitonos desde la nota base (tónica).
namespace Scales
{
    struct ScaleDef
    {
        const char* name;        // nombre que ve el usuario
        const char* feeling;     // descripción corta del "sentimiento"
        std::vector<int> steps;  // semitonos desde la tónica
    };

    inline const std::vector<ScaleDef>& all()
    {
        static const std::vector<ScaleDef> list = {
            { "Mayor",                "Alegre, brillante",           { 0, 2, 4, 5, 7, 9, 11 } },
            { "Menor natural",        "Triste, emotiva",             { 0, 2, 3, 5, 7, 8, 10 } },
            { "Menor armonica",       "Oscura, oriental, trap",      { 0, 2, 3, 5, 7, 8, 11 } },
            { "Menor melodica",       "Jazz, elegante",              { 0, 2, 3, 5, 7, 9, 11 } },
            { "Pentatonica mayor",    "Facil, nunca suena mal",      { 0, 2, 4, 7, 9 } },
            { "Pentatonica menor",    "Facil, urbana, rock",         { 0, 3, 5, 7, 10 } },
            { "Blues",                "Sabrosa, con 'sucio'",        { 0, 3, 5, 6, 7, 10 } },
            { "Dorica",               "Menor con luz, lo-fi, funk",  { 0, 2, 3, 5, 7, 9, 10 } },
            { "Frigia",               "Tensa, flamenco, reggaeton",  { 0, 1, 3, 5, 7, 8, 10 } },
            { "Lidia",                "Sonadora, de pelicula",       { 0, 2, 4, 6, 7, 9, 11 } },
            { "Mixolidia",            "Mayor relajada, rock/pop",    { 0, 2, 4, 5, 7, 9, 10 } },
            { "Locria",               "Muy inestable, experimental", { 0, 1, 3, 5, 6, 8, 10 } },
            { "Frigia dominante",     "Arabe, corridos tumbados",    { 0, 1, 4, 5, 7, 8, 10 } },
            { "Hungara menor",        "Dramatica, misteriosa",       { 0, 2, 3, 6, 7, 8, 11 } },
            { "Cromatica (todas)",    "Todas las notas",             { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        };
        return list;
    }

    inline juce::String noteName (int pitchClass)
    {
        static const char* names[] = { "Do (C)", "Do# (C#)", "Re (D)", "Re# (D#)", "Mi (E)", "Fa (F)",
                                       "Fa# (F#)", "Sol (G)", "Sol# (G#)", "La (A)", "La# (A#)", "Si (B)" };
        return names[((pitchClass % 12) + 12) % 12];
    }

    inline juce::String shortNoteName (int midiNote)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[midiNote % 12]) + juce::String (midiNote / 12 - 1);
    }

    // Máscara de 12 notas (true = la nota pertenece a la escala) para una tónica dada.
    inline std::array<bool, 12> mask (int root, int scaleIndex)
    {
        std::array<bool, 12> m {};
        if (scaleIndex < 0 || scaleIndex >= (int) all().size())
            return m;
        for (int s : all()[(size_t) scaleIndex].steps)
            m[(size_t) ((root + s) % 12)] = true;
        return m;
    }
}
