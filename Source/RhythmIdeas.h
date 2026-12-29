#pragma once
#include "MelodyGenerator.h"

// Máquina de ritmos: en vez de una lista fija de compases, arma ritmos nuevos con los ingredientes de cada estilo.
namespace RhythmIdeas
{
    using Bar = std::array<bool, 16>;

    // Ritmos típicos de cada estilo ('x' = nota). Son el punto de partida; make() los mezcla, gira y recorta.
    inline const std::vector<const char*>& templates (int style)
    {
        static const std::vector<std::vector<const char*>> all = {
            /* Libre */       {},
            /* Pop */         { "x.x.x...x.x.x...", "x..x..x.x.......", "x.x..x.x..x.x...", "..x.x.x...x.x.x.", "x...x.x.x...x...",
                                "x.x.x.x.x.......", "..x.x.x.x...x...", "x..x..x...x.x.x.", "x.x...x.x.x.....", "....x.x.x.x.x..." },
            /* Trap */        { "x..x..x...x.x...", "x.xx..x..x.x.x..", "x..x.x..x..x.x.x", "x..x..x.x..x..x.", "xx..x..xx..x..x.",
                                "x.....x..x..x...", "x..x....x..x..x.", "..x..x..x.x..x..", "x...x..x..x...x.", "x..x..x..x......" },
            /* Reggaeton */   { "x..x..x.x..x..x.", "...x..x....x..x.", "x..x...xx..x....", "x..x..x...x..x..", "..xx..x...xx..x.",
                                "x..x..x.........", "x.x..xx.x.x..x..", "..x..x..x..x..x.", "x..xx.x.x..x....", "x.....x.x..x..x." },
            /* R&B */         { "x.......x...x...", "x.....x...x.....", "x...x.......x...", "..x.....x.x.....", "x.....x.x...x...",
                                "x..x......x.....", "..x...x.....x...", "x.........x.x.x.", "x...x..x........", "....x...x..x...." },
            /* Arpegio */     { "x.x.x.x.x.x.x.x.", "xxxxxxxxxxxxxxxx", "x.xxx.xxx.xxx.xx", "x..x..x.x..x..x.", "xx.xx.xx.xx.xx.x",
                                "x.xx.xx.xx.xx.x.", "xxx.xxx.xxx.xxx.", "x.x.xxx.x.x.xxx.", "xxxx.xxx.xxx.xx.", "x..xx..xx..xx..x" },
            /* Balada */      { "x...x...x...x...", "x.....x.x.......", "x...x.x.x.......", "x.......x...x.x.", "x...x...x.x.x...",
                                "x.....x.....x...", "..x.x...x.......", "x.x.x...x.......", "x...........x.x.", "....x...x...x..." },
            /* Regional */    { "x.xx.xx.x.xx.xx.", "xx.xx.x.xx.xx.x.", "x.x.xx.xx.x.xx.x", "x..x.xx.x..x.xx.", "x.xx.x.xx.xx.x..",
                                "x..x..x..x..x.x.", "xxx.x.x.xxx.x...", "x.xx..x.xx..x.x.", "..x.xx.x..x.xx..", "x.x.x.xxx.x.x..." },
            /* Electronica */ { "x.x.x.x.x.x.x.x.", "x..x..x..x..x.x.", "x.xx.xx.x.xx.xx.", "x..x..x.x..x..x.", "xx.x.xx.xx.x.xx.",
                                "..x...x...x...x.", "x.xx.x..x.xx.x..", "x..x..x..x..x..x", "x.x..x.x.x..x.x.", "xx..xx..xx..x.x." },
            /* Dancehall */   { "x..x..x...x.x...", "x..x..x.x..x..x.", "..x..x....x..x..", "x..x...x..x..x..", "x.x..x..x.x..x..",
                                "x..x..x.....x...", "...x..x.x..x....", "x.....x...x..x..", "..x.x.x...x.x...", "x..xx...x..xx..." },
            /* Afrobeat */    { "x..x..x...x..x..", "x.x..x.x..x.x...", "..x.x..x.x..x.x.", "x...x.x..x.x..x.", "x.x...x.x.x...x.",
                                "..x..x.x....x.x.", "x..x...x.x..x...", ".x.x..x..x.x..x.", "x.x..x....x..x..", "...x.x.x...x.x.." },
            /* Dembow */      { "x..x..x.x..x..x.", "x.x.x..x.x.x..x.", "..x..x..x.x..x..", "xx.x.x..xx.x.x..", "x..x.x.x..x.x.x.",
                                "x..xx..xx..xx.x.", "x.xx..x.x.xx....", "xxx...x.xxx...x.", "...x..x....x.xx.", "x..x..xxx..x...." },
            /* Hip Hop */     { "x.....x.x.......", "x...x..x..x.....", "x.x...x...x.x...", "..x.x...x.....x.", "x......xx...x...",
                                "x..x....x.x.....", "....x.x...x..x..", "x.x.....x..x....", "x.....xx....x...", "..x..x....x....." },
            /* Funk */        { "x..x..x...x..x..", "x.x..x.x..x..x..", "xx.x..x.xx.x..x.", "x..x..x.x.x.x...", "x.xx..x.x.xx..x.",
                                "x..x..x..x..x...", "xxx..x..xxx..x..", "..x..x..x..x.x..", "x.x.xx..x.x.xx..", "x...x..xx...x..." },
            /* Caribe */      { "x.xx.x.xx.x.x.x.", "x..x.x.x..x.x.x.", ".x.x.xx..x.x.xx.", "x.x.x..x.x.x..x.", "x..x..x.x.x.x.x.",
                                "..xx..xx..xx.x..", "x.x.xx.x..x.x...", "x..x..xx.x..x...", ".xx.x.x..xx.x.x.", "x.xx.x....xx.x.." },
        };
        return all[(size_t) juce::jlimit (0, (int) all.size() - 1, style)];
    }

    inline int count (const Bar& b) { int n = 0; for (bool x : b) n += x; return n; }
    inline Bar parse (const char* t) { Bar b {}; for (int i = 0; i < 16; ++i) b[(size_t) i] = t[i] == 'x'; return b; }

    // Reparte "hits" golpes lo más parejo posible en 16 pasos (así nacen el tresillo, el cinquillo, etc.) y lo gira.
    inline Bar euclid (int hits, int rotation)
    {
        Bar b {};
        hits = juce::jlimit (1, 16, hits);
        for (int i = 0; i < 16; ++i) b[(size_t) ((i + rotation) % 16)] = (i * hits) % 16 < hits;
        return b;
    }

    // Un compás armado con grupitos de pasos (3+3+2, 3+3+3+3+4...).
    inline Bar fromCells (juce::Random& r, bool syncopated, bool slow)
    {
        static const std::vector<std::vector<int>> whole = { { 3, 3, 3, 3, 4 }, { 3, 3, 4, 3, 3 }, { 3, 3, 3, 3, 2, 2 }, { 5, 5, 6 }, { 3, 4, 3, 6 },
                                                            { 6, 6, 4 }, { 6, 4, 6 }, { 2, 3, 3, 2, 3, 3 }, { 3, 5, 3, 5 }, { 4, 3, 3, 6 }, { 7, 3, 6 }, { 5, 3, 5, 3 } };
        static const std::vector<std::vector<int>> syncCells = { { 3, 3, 2 }, { 3, 2, 3 }, { 2, 3, 3 }, { 3, 1, 2, 2 }, { 3, 5 }, { 1, 2, 3, 2 }, { 5, 3 }, { 2, 1, 3, 2 } };
        static const std::vector<std::vector<int>> evenCells = { { 4, 4 }, { 4, 2, 2 }, { 2, 2, 4 }, { 2, 2, 2, 2 }, { 6, 2 }, { 2, 6 }, { 2, 4, 2 }, { 3, 3, 2 }, { 1, 1, 2, 4 } };
        static const std::vector<std::vector<int>> slowCells = { { 8 }, { 4, 4 }, { 6, 2 }, { 2, 6 }, { 3, 5 }, { 5, 3 } };
        Bar b {};
        auto put = [&b] (int at, const std::vector<int>& cell) { for (int len : cell) { if (at < 16) b[(size_t) at] = true; at += len; } };
        auto pick = [&r] (const std::vector<std::vector<int>>& v) -> const std::vector<int>& { return v[(size_t) r.nextInt ((int) v.size())]; };
        if (r.nextFloat() < 0.35f) { put (0, pick (whole)); return b; }
        const auto& cells = slow ? slowCells : (syncopated ? syncCells : evenCells);
        put (0, pick (cells));
        put (8, r.nextFloat() < 0.25f ? pick (evenCells) : pick (cells));
        return b;
    }

    inline Bar rotate (const Bar& b, int by)
    {
        Bar o {};
        for (int i = 0; i < 16; ++i) o[(size_t) ((i + by) % 16)] = b[(size_t) i];
        return o;
    }

    // Un compás nuevo con el sabor del estilo. density: 0 = pocas notas, 1 = muchas.
    inline Bar make (int style, float density, juce::Random& r)
    {
        const auto& t = templates (style);
        auto any = [&] { return parse (t[(size_t) r.nextInt ((int) t.size())]); };
        const bool slow = style == Styles::RnB || style == Styles::Balada || style == Styles::HipHop;
        const bool sync = ! slow && style != Styles::Pop && style != Styles::Electronica && style != Styles::Libre;

        float usual = 7.0f;   // notas por compás normales en el estilo
        if (! t.empty())
        {
            usual = 0.0f;
            for (auto* x : t) usual += (float) count (parse (x));
            usual /= (float) t.size();
        }
        const float target = juce::jlimit (1.5f, 16.0f, usual * (0.55f + density * 0.9f));

        Bar bar {};
        const float x = r.nextFloat();
        if (r.nextFloat() < (t.empty() ? 0.55f : 0.08f))
        {
            // totalmente libre: cada paso se decide solo, con más peso en los tiempos
            static const float weight[16] = { 1.0f, 0.25f, 0.5f, 0.3f, 0.8f, 0.25f, 0.5f, 0.35f, 0.9f, 0.25f, 0.5f, 0.3f, 0.8f, 0.3f, 0.55f, 0.35f };
            for (int i = 0; i < 16; ++i) bar[(size_t) i] = r.nextFloat() < weight[i] * target / 8.0f;
        }
        else if (! t.empty() && x < 0.28f) bar = any();
        else if (! t.empty() && x < 0.55f)
        {
            // mitad de un ritmo con mitad de otro (o cuartos cruzados)
            const auto a = any(), b = any();
            const int cut = r.nextFloat() < 0.7f ? 8 : (r.nextBool() ? 4 : 12);
            for (int i = 0; i < 16; ++i) bar[(size_t) i] = i < cut ? a[(size_t) i] : b[(size_t) i];
        }
        else if (! t.empty() && x < 0.64f) bar = rotate (any(), 2 * (1 + r.nextInt (7)));
        else if (x < 0.84f) bar = fromCells (r, sync || r.nextFloat() < 0.35f, slow);
        else bar = euclid (juce::roundToInt (target + (r.nextFloat() - 0.5f) * 3.0f), r.nextInt (style == Styles::Arpegio ? 2 : 8));

        // un respiro: deja un hueco al inicio o al final para que la frase no sea corrida
        if (style != Styles::Arpegio && r.nextFloat() < 0.28f)
        {
            const int len = 2 + r.nextInt (4);
            const int from = r.nextFloat() < 0.65f ? 16 - len : 0;
            for (int i = from; i < from + len; ++i) bar[(size_t) i] = false;
        }
        // un golpe se adelanta un paso (síncopa)
        if (r.nextFloat() < 0.3f)
        {
            const int i = 2 * (1 + r.nextInt (7));
            if (bar[(size_t) i] && ! bar[(size_t) (i - 1)]) { bar[(size_t) i] = false; bar[(size_t) (i - 1)] = true; }
        }

        // ajustar a la cantidad de notas pedida, con margen para que no todos queden iguales
        const int lo = juce::jmax (1, juce::roundToInt (target - 2.0f)), hi = juce::jlimit (lo, 16, juce::roundToInt (target + 2.0f));
        for (int guard = 0; count (bar) > hi && guard < 200; ++guard)
        {
            const int i = r.nextInt (16);
            if (bar[(size_t) i] && (i % 4 != 0 || r.nextFloat() < 0.3f)) bar[(size_t) i] = false;
        }
        for (int guard = 0; count (bar) < lo && guard < 200; ++guard)
        {
            const int i = r.nextInt (16);
            if (! bar[(size_t) i] && (i % 2 == 0 || r.nextFloat() < 0.25f)) bar[(size_t) i] = true;
        }
        if (count (bar) == 0) bar[0] = true;
        return bar;
    }
}
