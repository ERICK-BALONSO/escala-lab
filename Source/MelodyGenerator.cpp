#include "MelodyGenerator.h"
#include "RhythmIdeas.h"
#include "Scales.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace
{
    enum LengthMode { Short, Legato, Long };

    struct StyleDef
    {
        const char* name;
        LengthMode lengths;
        float extraLeaps;      // suma a los saltos
        float repeatNotes;     // probabilidad de repetir la misma nota
        bool arpeggio;         // recorre las notas del acorde
        float octaveJumps;     // probabilidad de brincar una octava
        int registerShift;     // mueve la melodía arriba/abajo (en notas de la escala)
        float rolls;           // probabilidad de redobles rápidos (1/32 y tresillos)
    };

    // Los ritmos de cada estilo están en RhythmIdeas.h
    const std::vector<StyleDef>& styles()
    {
        static const std::vector<StyleDef> s = {
            { "Libre",                    Legato, 0.0f,  0.12f, false, 0.0f,  0,  0.0f },
            { "Pop pegajoso",             Legato, -0.1f, 0.25f, false, 0.0f,  0,  0.0f },
            { "Trap / Drill",             Short,  0.15f, 0.30f, false, 0.10f, -1, 0.35f },
            { "Reggaeton",                Short,  0.0f,  0.30f, false, 0.0f,  0,  0.0f },
            { "R&B / Lo-fi",              Long,   0.1f,  0.08f, false, 0.0f,  1,  0.0f },
            { "Arpegio",                  Short,  0.0f,  0.0f,  true,  0.05f, 0,  0.0f },
            { "Balada",                   Long,   0.05f, 0.05f, false, 0.0f,  1,  0.0f },
            { "Regional / Corridos",      Short,  0.2f,  0.10f, false, 0.0f,  0,  0.12f },
            { "Electronica / Hook",       Short,  0.0f,  0.35f, false, 0.18f, 0,  0.12f },
            { "Dancehall",                Short,  0.05f, 0.30f, false, 0.0f,  0,  0.0f },
            { "Afrobeat",                 Legato, 0.0f,  0.20f, false, 0.0f,  1,  0.0f },
            { "Dembow",                   Short,  0.05f, 0.40f, false, 0.05f, 0,  0.12f },
            { "Hip Hop / Rap",            Legato, 0.1f,  0.15f, false, 0.0f,  0,  0.0f },
            { "Funk brasileno",           Short,  0.1f,  0.40f, false, 0.15f, 0,  0.12f },
            { "Caribeno (soca, calypso)", Short,  0.0f,  0.20f, false, 0.0f,  1,  0.0f },
        };
        return s;
    }

    const char* contourNames[] = { "sube y baja", "va subiendo", "va bajando", "en ola", "tranquila",
                                   "baja y sube", "sube de golpe", "olas chicas", "sube por escalones", "se abre al final" };
    constexpr int numContours = 10;
    const char* structures[] = { "AABA", "ABAB", "AABC", "ABAC", "AAAB", "ABCA", "ABAB'", "AA'BA",
                                 "AABB", "ABBA", "ABCB", "ABBC", "ABCD", "AA'BC", "ABA'C", "AAA'B", "AB'AC", "ABCA'" };

    // Las formas de armar una frase. Cada una da melodías con otra personalidad.
    enum Idea { Paseo, Secuencia, Pedal, Riff, Escalera, Zigzag, Canto, AcordeRoto, Pregunta, Cascada, SaltoRelleno, Adorno, numIdeas };
    const char* ideaNames[] = { "paseo", "secuencia", "nota pedal", "riff en bucle", "escalera", "zigzag", "tipo canto", "acorde roto",
                                "pregunta y respuesta", "cascada", "salto y relleno", "adornos" };

    std::vector<int> buildPool (const std::array<bool, 12>& allowed, int low, int high)
    {
        std::vector<int> pool;
        for (int n = low; n <= high; ++n)
            if (allowed[(size_t) (n % 12)])
                pool.push_back (n);
        return pool;
    }

    int nearestIndex (const std::vector<int>& pool, int pitch)
    {
        int best = 0, bestDist = 1000;
        for (int i = 0; i < (int) pool.size(); ++i)
        {
            const int d = std::abs (pool[(size_t) i] - pitch);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    using Mask = std::array<bool, 12>;
    int countNotes (const Mask& m) { int n = 0; for (bool b : m) n += b; return n; }

    // Notas del acorde de la tónica (1, 3 y 5) que existan en la escala.
    Mask chordTones (const Mask& allowed, int root)
    {
        Mask c {};
        auto has = [&] (int i) { return allowed[(size_t) ((root + i) % 12)]; };
        c[(size_t) root] = true;
        if (has (3)) c[(size_t) ((root + 3) % 12)] = true;
        else if (has (4)) c[(size_t) ((root + 4) % 12)] = true;
        if (has (7)) c[(size_t) ((root + 7) % 12)] = true;
        else if (has (6)) c[(size_t) ((root + 6) % 12)] = true;
        return c;
    }

    // Escalas conocidas (5 a 7 notas) que caben completas dentro de las notas permitidas.
    std::vector<Mask> scalesInside (const Mask& allowed, int root, int minNotes, int maxNotes)
    {
        std::vector<Mask> out;
        for (int i = 0; i < (int) Scales::all().size(); ++i)
        {
            const auto m = Scales::mask (root, i);
            const int n = countNotes (m);
            bool inside = n >= minNotes && n <= maxNotes;
            for (size_t k = 0; k < 12; ++k) inside = inside && (! m[k] || allowed[k]);
            if (inside) out.push_back (m);
        }
        return out;
    }

    // Las notas que usará ESTA melodía. Siempre salen de la escala elegida, pero no siempre se usan todas:
    // un gancho con 4 o 5 notas suena muy distinto a uno que recorre la escala completa.
    Mask pickPalette (const Mask& scale, int root, juce::Random& r)
    {
        const int n = countNotes (scale);
        const float x = r.nextFloat();
        if (n <= 4 || x < 0.55f) return scale;
        if (n >= 6 && x < 0.75f)
        {
            const auto five = scalesInside (scale, root, 5, n - 1);
            if (! five.empty()) return five[(size_t) r.nextInt ((int) five.size())];
        }
        auto m = chordTones (scale, root);
        const int want = juce::jmin (n, 4 + r.nextInt (2));
        for (int guard = 0; countNotes (m) < want && guard < 200; ++guard)
        {
            const auto k = (size_t) r.nextInt (12);
            if (scale[k]) m[k] = true;
        }
        return m;
    }

    double contourTarget (int type, double t) // t de 0 a 1, devuelve -1..1
    {
        switch (type)
        {
            case 0:  return std::sin (t * juce::MathConstants<double>::pi) * 1.4 - 0.4;   // arco
            case 1:  return -0.8 + 1.6 * t;                                              // sube
            case 2:  return 0.8 - 1.6 * t;                                               // baja
            case 3:  return 0.8 * std::sin (t * juce::MathConstants<double>::twoPi * 2); // ola
            case 5:  return 0.6 - std::sin (t * juce::MathConstants<double>::pi) * 1.4;   // valle
            case 6:  return t < 0.5 ? -0.5 : 0.7;                                        // brinco a la mitad
            case 7:  return 0.6 * std::sin (t * juce::MathConstants<double>::twoPi * 4); // olas chicas
            case 8:  return -0.7 + 0.45 * std::floor (t * 3.99);                         // escalones
            case 9:  return t < 0.7 ? -0.2 : -0.2 + (t - 0.7) * 3.6;                     // se abre al final
            default: return 0.0;                                                         // tranquila
        }
    }

    struct Ctx
    {
        const GeneratorSettings& s;
        const StyleDef& st;
        int styleId;
        const std::vector<int>& pool;     // notas que puede usar esta melodía, de grave a aguda
        std::vector<Mask> chords;         // acorde de cada tramo (aunque no se escuche, guía a la melodía)
        int centerIdx;
        int span;          // cuántas notas puede alejarse
        int contour;
        int perOctave;     // notas por octava
        int totalSteps;
        juce::Random& r;

        const Mask& chordAt (double step) const
        {
            const int per = juce::jmax (1, totalSteps / (int) chords.size());
            return chords[(size_t) juce::jlimit (0, (int) chords.size() - 1, (int) step / per)];
        }
        bool isChord (int idx, double step) const { return chordAt (step)[(size_t) (pool[(size_t) idx] % 12)]; }
    };

    int clampIdx (const Ctx& c, int i) { return juce::jlimit (0, (int) c.pool.size() - 1, i); }

    // Si se va muy arriba o muy abajo, rebota hacia el centro (en vez de quedarse pegada en el borde).
    int foldIdx (const Ctx& c, int i)
    {
        const int room = c.span + 2, lo = juce::jmax (0, c.centerIdx - room), hi = juce::jmin ((int) c.pool.size() - 1, c.centerIdx + room);
        for (int guard = 0; guard < 8 && (i < lo || i > hi); ++guard) i = i < lo ? 2 * lo - i : 2 * hi - i;
        return juce::jlimit (lo, hi, i);
    }

    int toChord (const Ctx& c, int idx, double step)
    {
        if (c.isChord (idx, step)) return idx;
        const int first = c.r.nextBool() ? 1 : -1;
        for (int d : { first, -first, 2 * first, -2 * first })
        {
            const int j = clampIdx (c, idx + d);
            if (c.isChord (j, step)) return j;
        }
        return idx;
    }

    // Ritmo para un pedazo de "unitSteps" pasos.
    std::vector<int> makeOnsets (const Ctx& c, int unitStart, int unitSteps)
    {
        auto& r = c.r;
        const auto& s = c.s;
        std::array<bool, 16> bar {};
        bool hasUserRhythm = false;
        for (bool b : s.rhythm) hasUserRhythm |= b;

        if (s.useRhythm && hasUserRhythm)
        {
            bar = s.rhythm;
            for (int i = 1; i < 16; ++i)
                if (r.nextFloat() < s.rhythmFreedom * (bar[(size_t) i] ? 0.5f : 0.2f))   // quitar golpes sí, agregar pocos
                    bar[(size_t) i] = ! bar[(size_t) i];
        }
        else bar = RhythmIdeas::make (c.styleId, s.density, r);

        // Si el pedazo es de medio compás, usa la mitad que le toca.
        const int offset = unitStart % 16;
        std::vector<int> on;
        for (int i = 0; i < unitSteps; ++i)
            if (bar[(size_t) ((i + offset) % 16)]) on.push_back (i);
        if (on.empty()) on = { 0 };
        return on;
    }

    // Qué tan grande es un paso de la melodía: casi siempre 1 o 2 notas, y a veces un salto.
    int stepSize (const Ctx& c, float jumps)
    {
        auto& r = c.r;
        if (r.nextFloat() < 0.06f + jumps * 0.45f) return 2 + r.nextInt (2 + (int) (jumps * 4.0f));
        return r.nextFloat() < 0.3f ? 2 : 1;
    }

    // Las alturas (posición dentro de pool) para una lista de golpes, según la idea elegida.
    std::vector<int> makeLine (Ctx& c, int idea, const std::vector<double>& at, int unitSteps, int& idx)
    {
        auto& r = c.r;
        const int K = (int) at.size();
        std::vector<int> out ((size_t) K, idx);
        if (K == 0) return out;
        const float jumps = juce::jlimit (0.0f, 1.0f, c.s.jumps + c.st.extraLeaps);
        const int dir = r.nextBool() ? 1 : -1;
        auto target = [&] (double step) { return c.centerIdx + (int) std::round (contourTarget (c.contour, step / juce::jmax (1, c.totalSteps)) * c.span); };
        // cada pedazo empieza cerca de donde va el dibujo de la melodía
        int from = idx;
        if (r.nextFloat() < 0.6f) from = (idx + target (at[0]) + 1) / 2;
        from = foldIdx (c, from + r.nextInt (3) - 1);

        switch (idea)
        {
            case Secuencia:   // un dibujito que se repite cada vez más arriba o más abajo
            {
                const int len = 2 + r.nextInt (3), shift = dir * (1 + r.nextInt (2));
                std::vector<int> cell { 0 };
                for (int i = 1; i < len; ++i) cell.push_back (cell.back() + (r.nextBool() ? 1 : -1) * stepSize (c, jumps));
                for (int k = 0; k < K; ++k) out[(size_t) k] = from + cell[(size_t) (k % len)] + shift * (k / len);
                break;
            }
            case Pedal:       // una nota fija y otra que se mueve
            {
                const int anchor = toChord (c, from, at[0]);
                const int every = 2 + r.nextInt (2), phase = r.nextInt (every);
                int moving = anchor + dir * (2 + r.nextInt (3));
                for (int k = 0; k < K; ++k)
                {
                    if (k % every == phase) out[(size_t) k] = anchor;
                    else { out[(size_t) k] = moving; moving += (r.nextFloat() < 0.65f ? -dir : dir) * (r.nextFloat() < 0.75f ? 1 : 2); if (moving == anchor) moving += dir; }
                }
                break;
            }
            case Riff:        // pocas notas en bucle: se cruza con el ritmo y engancha
            {
                const int len = 3 + r.nextInt (4);
                std::vector<int> loop { 0 };
                for (int i = 1; i < len; ++i) loop.push_back (r.nextFloat() < c.st.repeatNotes ? loop.back() : r.nextInt (3 + (int) (jumps * 5.0f) + 1) * (r.nextFloat() < 0.6f ? dir : -dir));
                for (int k = 0; k < K; ++k) out[(size_t) k] = from + loop[(size_t) (k % len)];
                break;
            }
            case Escalera:    // dos pasos adelante, uno atrás
            {
                const int up = 2 + r.nextInt (2), back = 1 + r.nextInt (up - 1);
                int cur = from;
                const bool swap = r.nextBool();
                for (int k = 0; k < K; ++k) { out[(size_t) k] = cur; cur += ((k % 2 == 0) != swap) ? dir * up : -dir * back; }
                break;
            }
            case Zigzag:      // brincos que se abren o se cierran
            {
                const bool opening = r.nextBool();
                const int maxOpen = 3 + (int) (jumps * 4.0f);
                for (int k = 0; k < K; ++k)
                {
                    const int w = opening ? juce::jmin (maxOpen, 1 + k / 2) : juce::jmax (1, maxOpen - k / 2);
                    out[(size_t) k] = from + (k % 2 == 0 ? 0 : dir * w) + (k / 4) * (opening ? 0 : dir);
                }
                break;
            }
            case Canto:       // casi en una sola nota, como quien habla, y un giro
            {
                const int main = toChord (c, from, at[0]), other = main + dir * (1 + r.nextInt (2)), leap = main - dir * (2 + r.nextInt (2));
                for (int k = 0; k < K; ++k)
                {
                    const float x = r.nextFloat();
                    out[(size_t) k] = x < 0.5f ? main : (x < 0.85f ? other : leap);
                }
                if (K > 2) out[(size_t) K - 1] = r.nextBool() ? leap : other;
                break;
            }
            case AcordeRoto:  // recorre las notas del acorde con un orden inventado
            {
                const int len = 3 + r.nextInt (c.st.arpeggio ? 6 : 4);
                std::vector<int> order;
                const int kind = r.nextInt (4), reach = 3 + r.nextInt (3);
                for (int i = 0; i < len; ++i)
                    order.push_back (kind == 0 ? i % reach : kind == 1 ? (reach - 1) - i % reach : kind == 2 ? (i * 2) % (reach + 1) : r.nextInt (reach + 1));
                for (int k = 0; k < K; ++k)
                {
                    std::vector<int> ladder;
                    for (int j = juce::jmax (0, from - c.perOctave / 2); j < (int) c.pool.size() && (int) ladder.size() < 7; ++j)
                        if (c.isChord (j, at[(size_t) k])) ladder.push_back (j);
                    if (ladder.empty()) ladder.push_back (from);
                    out[(size_t) k] = ladder[(size_t) juce::jmin ((int) ladder.size() - 1, order[(size_t) (k % len)])];
                    if (! c.st.arpeggio && r.nextFloat() < 0.15f) out[(size_t) k] += r.nextBool() ? 1 : -1;
                }
                break;
            }
            case Pregunta:    // la primera mitad pregunta y la segunda contesta al revés
            {
                const int half = juce::jmax (1, (K + 1) / 2);
                int cur = from;
                for (int k = 0; k < half; ++k) { out[(size_t) k] = cur; cur += (r.nextFloat() < 0.75f ? dir : -dir) * stepSize (c, jumps); }
                for (int k = half; k < K; ++k) out[(size_t) k] = out[(size_t) half - 1] - (out[(size_t) (k - half)] - from) - dir;
                break;
            }
            case Cascada:     // baja corriendo y vuelve a subir de un brinco
            {
                const int len = 3 + r.nextInt (4), top = from + dir * (2 + r.nextInt (3));
                for (int k = 0; k < K; ++k) out[(size_t) k] = top - dir * (k % len) + (k / len) * (r.nextBool() ? 0 : -dir);
                break;
            }
            case SaltoRelleno: // un salto y luego pasitos de regreso
            {
                int cur = from, left = 0, d = dir;
                for (int k = 0; k < K; ++k)
                {
                    out[(size_t) k] = cur;
                    if (left == 0) { const int jump = 3 + r.nextInt (2 + (int) (jumps * 3.0f)); cur += d * jump; left = 1 + r.nextInt (jump); }
                    else { cur -= d; if (--left == 0 && r.nextFloat() < 0.4f) d = -d; }
                }
                break;
            }
            case Adorno:      // le da vueltas a una nota del acorde
            {
                static const int turns[6][4] = { { 0, 1, 0, -1 }, { 1, 0, -1, 0 }, { -1, 0, 0, 1 }, { 0, 0, 1, -1 }, { 0, -1, -2, 0 }, { 2, 1, 0, 0 } };
                const auto& turn = turns[r.nextInt (6)];
                int home = toChord (c, from, at[0]);
                for (int k = 0; k < K; ++k)
                {
                    if (k > 0 && k % 4 == 0) home = toChord (c, foldIdx (c, home + (r.nextBool() ? 1 : -1) * (1 + r.nextInt (2))), at[(size_t) k]);
                    out[(size_t) k] = home + turn[k % 4] * dir;
                }
                break;
            }
            default:          // paseo: camina hacia donde va el dibujo
            {
                int cur = from;
                for (int k = 0; k < K; ++k)
                {
                    if (k > 0 && r.nextFloat() >= c.st.repeatNotes)
                    {
                        const int tg = target (at[(size_t) k]);
                        const int toward = tg > cur ? 1 : (tg < cur ? -1 : (r.nextBool() ? 1 : -1));
                        cur = foldIdx (c, cur + (r.nextFloat() < 0.65f ? toward : -toward) * stepSize (c, jumps));
                    }
                    out[(size_t) k] = cur;
                }
                break;
            }
        }

        const bool lift = c.st.octaveJumps > 0.0f && r.nextFloat() < c.st.octaveJumps * 3.0f;
        const int liftAt = r.nextInt (K);
        for (int k = 0; k < K; ++k)
        {
            auto& i = out[(size_t) k];
            i = foldIdx (c, i);
            if (k > 0 && idea != Paseo && ! c.st.arpeggio && r.nextFloat() < c.st.repeatNotes * 0.4f) i = out[(size_t) k - 1];
            if (lift && k == liftAt) i = clampIdx (c, i + (i > c.centerIdx ? -1 : 1) * c.perOctave);
            // en los tiempos fuertes, preferir notas del acorde (suena más "correcto")
            const int inBar = (int) at[(size_t) k] % 16;
            if (c.st.arpeggio || (inBar % 8 == 0 && r.nextFloat() < 0.85f)) i = toChord (c, i, at[(size_t) k]);
        }
        juce::ignoreUnused (unitSteps);
        idx = out.back();
        return out;
    }

    // Crea un pedazo de melodía nuevo (motivo).
    std::vector<MelodyNote> makeMotif (Ctx& c, int idea, LengthMode lengths, int unitStart, int unitSteps, int& idx)
    {
        auto& r = c.r;
        const auto onsets = makeOnsets (c, unitStart, unitSteps);
        std::vector<double> at;
        for (int o : onsets) at.push_back (unitStart + o);
        const auto line = makeLine (c, idea, at, unitSteps, idx);

        std::vector<MelodyNote> notes;
        for (size_t k = 0; k < onsets.size(); ++k)
        {
            const int on = onsets[k];
            const int gap = ((k + 1 < onsets.size()) ? onsets[k + 1] : unitSteps) - on;
            int len = gap;
            switch (lengths)
            {
                case Short:  len = juce::jmin (gap, 1 + r.nextInt (2)); break;
                case Legato: len = juce::jmin (gap, 4); if (len > 1 && r.nextFloat() < 0.25f) --len; break;
                case Long:   len = juce::jmin (gap, 8); break;
            }
            MelodyNote n;
            n.pitch = c.pool[(size_t) line[k]];
            n.start = on;
            n.length = juce::jmax (1, len);
            n.velocity = (on % 4 == 0) ? 105 + r.nextInt (18) : 78 + r.nextInt (22);
            notes.push_back (n);
        }
        return notes;
    }

    // Redoble: parte una nota en 2, 3 o 4 golpecitos (el sello del trap).
    void addRoll (const Ctx& c, std::vector<MelodyNote>& m, int unitSteps)
    {
        if (m.empty()) return;
        auto& r = c.r;
        const size_t k = (size_t) r.nextInt ((int) m.size());
        const auto n = m[k];
        const double room = (k + 1 < m.size() ? m[k + 1].start : (double) unitSteps) - n.start;
        if (room < 1.0) return;
        const double space = juce::jmin (2.0, room);
        const int hits = space >= 2.0 ? 3 + r.nextInt (2) : 2;
        const int slide = r.nextFloat() < 0.5f ? 0 : (r.nextBool() ? 1 : -1);
        const int base = nearestIndex (c.pool, n.pitch);
        std::vector<MelodyNote> roll;
        for (int h = 0; h < hits; ++h)
            roll.push_back ({ c.pool[(size_t) clampIdx (c, base + slide * h)], n.start + space * h / hits, space / hits * 0.95, juce::jlimit (50, 120, n.velocity - 6 * (hits - 1 - h)) });
        m.erase (m.begin() + (std::ptrdiff_t) k);
        m.insert (m.begin() + (std::ptrdiff_t) k, roll.begin(), roll.end());
    }

    constexpr int numTransforms = 9;

    // Cambia un poco un motivo que se repite (para que no suene a copia exacta).
    // Los tiempos de m van desde 0; unitStart dice en qué parte de la melodía va a quedar.
    std::vector<MelodyNote> transform (Ctx& c, std::vector<MelodyNote> m, int kind, int unitStart)
    {
        auto& r = c.r;
        if (m.empty()) return m;
        auto idxOf = [&] (const MelodyNote& n) { return nearestIndex (c.pool, n.pitch); };
        auto put = [&] (MelodyNote& n, int i) { n.pitch = c.pool[(size_t) foldIdx (c, i)]; };
        switch (kind)
        {
            case 1: // mover todo arriba o abajo dentro de la escala
            {
                const int shift = (r.nextBool() ? 1 : -1) * (1 + r.nextInt (3));
                for (auto& n : m) put (n, idxOf (n) + shift);
                break;
            }
            case 2: // espejo: lo que subía ahora baja
            {
                const int pivot = idxOf (m.front());
                for (auto& n : m) put (n, 2 * pivot - idxOf (n));
                break;
            }
            case 3: // cambiar el final
            {
                const size_t from = m.size() > 3 ? m.size() - 2 - (size_t) r.nextInt (2) : m.size() / 2;
                for (size_t i = from; i < m.size(); ++i) put (m[i], idxOf (m[i]) + (r.nextBool() ? 1 : -1) * (1 + r.nextInt (3)));
                break;
            }
            case 4: // mismo ritmo, notas un poco distintas
            {
                const size_t sure = (size_t) r.nextInt ((int) m.size());
                for (size_t i = 0; i < m.size(); ++i)
                    if (i == sure || r.nextFloat() < 0.35f) put (m[i], idxOf (m[i]) + (r.nextBool() ? 1 : -1));
                break;
            }
            case 5: // las mismas notas en orden contrario
                for (size_t i = 0, j = m.size() - 1; i < j; ++i, --j) std::swap (m[i].pitch, m[j].pitch);
                break;
            case 6: // seguir al acorde que toca en este lugar
                for (auto& n : m)
                    if ((int) n.start % 4 == 0 || n.length >= 3.0) n.pitch = c.pool[(size_t) toChord (c, idxOf (n), unitStart + n.start)];
                break;
            case 7: // quitar notas: deja respirar
                if (m.size() > 3 && ! c.s.useRhythm)
                    for (size_t i = m.size() - 1; i > 0 && m.size() > 3; --i)
                        if (r.nextFloat() < 0.35f)
                        {
                            if (r.nextBool()) m[i - 1].length = juce::jmin (6.0, m[i].start + m[i].length - m[i - 1].start);
                            m.erase (m.begin() + (std::ptrdiff_t) i);
                        }
                break;
            case 8: // meter notas de paso entre las largas
                if (! c.s.useRhythm)
                    for (size_t i = 0; i + 1 < m.size(); ++i)
                        if (m[i + 1].start - m[i].start >= 2.0 && m[i].length >= 0.99 && r.nextFloat() < 0.45f)
                        {
                            const double half = std::floor ((m[i + 1].start - m[i].start) / 2.0);
                            const int a = idxOf (m[i]), b = idxOf (m[i + 1]);
                            MelodyNote n = m[i];
                            n.start += half;
                            n.length = juce::jmin (juce::jmax (1.0, m[i].length - half), m[i + 1].start - n.start);
                            n.velocity = juce::jmax (60, n.velocity - 14);
                            put (n, a == b ? a + (r.nextBool() ? 1 : -1) : (a + b) / 2);
                            m[i].length = juce::jmin (m[i].length, half);
                            m.insert (m.begin() + (std::ptrdiff_t) i + 1, n);
                            ++i;
                        }
                break;
            default: break; // 0 = igualito
        }
        return m;
    }

    // La última nota cae en la tónica para que suene "terminada".
    void landOnRoot (std::vector<MelodyNote>& notes, const std::vector<int>& pool, int root, int lengthSteps)
    {
        if (notes.empty()) return;
        auto& last = notes.back();
        int best = last.pitch, bestDist = 1000;
        for (int n : pool)
            if (n % 12 == root && std::abs (n - last.pitch) < bestDist) { best = n; bestDist = std::abs (n - last.pitch); }
        last.pitch = best;
        last.length = juce::jmax (last.length, juce::jmin (4.0, (double) lengthSteps - last.start));
    }

    // Los números al azar de semillas seguidas se parecen; revolverlos hace que cada melodía arranque de cero.
    juce::int64 scramble (juce::int64 seed)
    {
        auto z = (juce::uint64) seed + 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return (juce::int64) (z ^ (z >> 31));
    }

    int pickIdea (const StyleDef& st, juce::Random& r)
    {
        if (st.arpeggio) return AcordeRoto;
        return r.nextInt (numIdeas);
    }
}


// ---------------- Acordes ----------------
namespace
{
    // Progresiones por estilo, en grados de la escala (0 = tónica).
    const std::vector<std::vector<int>>& progressionsFor (int style, bool minor)
    {
        static const std::vector<std::vector<int>> minorGeneric = { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 5, 6, 0 }, { 0, 3, 5, 4 }, { 0, 6, 5, 6 }, { 0, 2, 5, 6 }, { 5, 6, 0, 0 }, { 0, 4, 5, 3 }, { 5, 3, 0, 6 } };
        static const std::vector<std::vector<int>> majorGeneric = { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 0, 3, 4, 3 }, { 5, 3, 0, 4 }, { 0, 3, 5, 4 }, { 0, 2, 3, 4 }, { 3, 0, 4, 5 }, { 0, 4, 3, 0 }, { 1, 4, 0, 0 } };
        static const std::vector<std::vector<int>> reggaetonMin = { { 0, 5, 2, 6 }, { 0, 5, 6, 0 }, { 0, 3, 5, 6 }, { 5, 6, 0, 0 } };
        static const std::vector<std::vector<int>> trapMin = { { 0, 5, 6, 4 }, { 0, 0, 5, 5 }, { 0, 3, 5, 4 }, { 0, 1, 0, 6 } };
        static const std::vector<std::vector<int>> afroMaj = { { 1, 4, 0, 0 }, { 0, 5, 3, 4 }, { 3, 4, 2, 5 }, { 0, 3, 1, 4 } };
        static const std::vector<std::vector<int>> rnb = { { 1, 4, 0, 5 }, { 3, 2, 1, 0 }, { 0, 5, 1, 4 } };
        static const std::vector<std::vector<int>> dembowMin = { { 0, 5, 2, 6 }, { 0, 6, 5, 6 }, { 0, 3, 4, 0 }, { 0, 5, 6, 4 } };
        static const std::vector<std::vector<int>> hiphopMin = { { 0, 5, 0, 5 }, { 0, 3, 6, 5 }, { 0, 6, 5, 4 }, { 0, 3, 0, 4 } };
        static const std::vector<std::vector<int>> hiphopMaj = { { 1, 4, 0, 5 }, { 0, 5, 3, 4 }, { 3, 4, 0, 0 } };
        static const std::vector<std::vector<int>> funkMin = { { 0, 0, 5, 6 }, { 0, 3, 0, 4 }, { 0, 6, 0, 6 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> funkMaj = { { 0, 4, 0, 4 }, { 0, 3, 4, 4 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> caribeMaj = { { 0, 3, 4, 0 }, { 0, 4, 0, 4 }, { 0, 3, 0, 4 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> caribeMin = { { 0, 3, 4, 0 }, { 0, 6, 5, 4 }, { 0, 5, 3, 4 } };

        switch (style)
        {
            case Styles::Reggaeton: case Styles::Dancehall: return minor ? reggaetonMin : majorGeneric;
            case Styles::Trap: case Styles::Electronica:    return minor ? trapMin : majorGeneric;
            case Styles::Afrobeat:                          return minor ? reggaetonMin : afroMaj;
            case Styles::RnB:                               return rnb;
            case Styles::Dembow:                            return minor ? dembowMin : majorGeneric;
            case Styles::HipHop:                            return minor ? hiphopMin : hiphopMaj;
            case Styles::FunkBR:                            return minor ? funkMin : funkMaj;
            case Styles::Caribe:                            return minor ? caribeMin : caribeMaj;
            default:                                        return minor ? minorGeneric : majorGeneric;
        }
    }

    // Una progresión para esta melodía: de las típicas del estilo, de las generales o inventada paso a paso.
    std::vector<int> pickProgression (int style, const GeneratorSettings& s, juce::Random& r)
    {
        std::vector<int> degrees;
        for (int i = 0; i < 12; ++i)
            if (s.allowed[(size_t) ((s.root + i) % 12)]) degrees.push_back (i);
        const int n = (int) degrees.size();
        const bool minor = s.allowed[(size_t) ((s.root + 3) % 12)] && ! s.allowed[(size_t) ((s.root + 4) % 12)];
        const float x = r.nextFloat();
        if (x < 0.6f || n != 7)
        {
            const auto& list = x < 0.42f ? progressionsFor (style, minor) : progressionsFor (Styles::Libre, minor);
            return list[(size_t) r.nextInt ((int) list.size())];
        }

        // inventada: cada acorde se escoge entre los que suelen seguirle, sin los que suenan raros (quinta disminuida)
        static const std::vector<std::vector<int>> nextOf = { { 5, 3, 4, 6, 2, 1 }, { 4, 0, 6, 3 }, { 5, 3, 6, 0 }, { 4, 0, 6, 1, 5 }, { 0, 5, 3 }, { 3, 6, 4, 2, 0 }, { 0, 2, 5, 3 } };
        auto stable = [&] (int d) { return (degrees[(size_t) ((d + 4) % 7)] - degrees[(size_t) d] + 12) % 12 == 7; };
        std::vector<int> prog { r.nextFloat() < 0.75f || ! stable (5) ? 0 : 5 };
        const int len = r.nextFloat() < 0.8f ? 4 : (r.nextBool() ? 2 : 8);
        for (int guard = 0; (int) prog.size() < len && guard < 100; ++guard)
        {
            const auto& options = nextOf[(size_t) prog.back()];
            const int d = options[(size_t) juce::jmin (r.nextInt ((int) options.size()), r.nextInt ((int) options.size()))];
            if (stable (d) && ! ((int) prog.size() == len - 1 && d == prog.front() && len > 2)) prog.push_back (d);
        }
        return prog;
    }

    int chordCount (const GeneratorSettings& s) { return juce::jmax (1, s.bars == 1 ? 2 : s.bars); }

    // Las notas del acorde de cada tramo, para que la melodía tenga hacia dónde ir aunque no pidas acordes.
    std::vector<Mask> chordMasks (const GeneratorSettings& s, const std::vector<int>& prog)
    {
        std::vector<int> degrees;
        for (int i = 0; i < 12; ++i)
            if (s.allowed[(size_t) ((s.root + i) % 12)]) degrees.push_back (i);
        const int n = (int) degrees.size();
        std::vector<Mask> out ((size_t) chordCount (s), chordTones (s.allowed, s.root));
        if (n < 6 || n > 8 || prog.empty()) return out;   // con 5 notas todo combina: basta la tónica
        for (size_t c = 0; c < out.size(); ++c)
        {
            out[c] = {};
            for (int k = 0; k < 3; ++k) out[c][(size_t) ((s.root + degrees[(size_t) ((prog[c % prog.size()] + 2 * k) % n)]) % 12)] = true;
        }
        return out;
    }

    const char* anyOf (juce::Random& r, std::initializer_list<const char*> list) { return *(list.begin() + r.nextInt ((int) list.size())); }

    // ritmo del acorde (por compás): 'x' = golpe, '-' = se sostiene
    const char* chordRhythmFor (int style, juce::Random& r)
    {
        switch (style)
        {
            case Styles::Reggaeton: return anyOf (r, { "x--x--x-x--x--x-", "x--x---x--x-----", "x-----x-x--x----", "...x--x-...x--x-", "x---------x--x--" });
            case Styles::Dancehall: return anyOf (r, { "x--x--x---x--x--", "x--x--x---------", "..x-..x-..x-..x-", "x--x----x--x----" });
            case Styles::Afrobeat:  return anyOf (r, { "x-----x---x-----", "--x---x---x---x-", "x--x---x--x-----", "..x-..x---x--x--", "x---x-x-----x---" });
            case Styles::Electronica: return anyOf (r, { "x---x---x---x---", "..x-..x-..x-..x-", "x--x--x--x--x---", "x-x---x-x---x-x-" });
            case Styles::Dembow:    return anyOf (r, { "x-.x-.x-x-.x-.x-", "x..x..x.x..x..x.", "x..x....x..x....", "..x..x....x..x.." });
            case Styles::HipHop:    return anyOf (r, { "x-------x-------", "x---------------", "x-----x---------", "x--x------x-----", "x-----------x---" });
            case Styles::FunkBR:    return anyOf (r, { "x--x--x---x--x--", "x--x--x---------", "x-..x-..x-..x-..", "x--x--x--x--x---" });
            case Styles::Caribe:    return anyOf (r, { "..x-..x-..x-..x-", "x-.x-.x-x-.x-.x-", "x--x--x-..x-x---", "x-x-..x-x-x-..x-" });
            case Styles::Trap:      return anyOf (r, { "x---------------", "x-------x-------", "x---------x-----", "x-----x---------" });
            case Styles::Pop:       return anyOf (r, { "x---------------", "x---x---x---x---", "x-----x-x-------", "x-------x---x---" });
            case Styles::Regional:  return anyOf (r, { "x---x---x---x---", "x-..x-x-x-..x-x-", "x---------------", "..x-..x-..x-..x-" });
            default:                return anyOf (r, { "x---------------", "x-------x-------", "x-----------x---" });
        }
    }

    // ritmo del bajo (por compás): 'x' = nota, '-' = se sostiene, '.' = silencio
    const char* bassRhythmFor (int style, juce::Random& r)
    {
        switch (style)
        {
            case Styles::Reggaeton: return anyOf (r, { "x--x----x--x----", "x-----x-x-------", "x--x--x-x--x--x-", "x-------x--x--x-", "x--x..x-x--x..x-" });
            case Styles::Dembow:    return anyOf (r, { "x..x..x.x..x..x.", "x--x--x-x--x--x-", "x...x..xx...x..x", "x..x....x..x..x." });
            case Styles::Trap:      return anyOf (r, { "x-------x-----x-", "x-----x---x-----", "x---------x--x--", "x--x------x-----", "x-------------x-", "x-----x-----x-x-" });
            case Styles::HipHop:    return anyOf (r, { "x-----x-x-------", "x--.x-----x-----", "x-----..x--x----", "x-x-----..x-----", "x-------..x-x---" });
            case Styles::Dancehall: return anyOf (r, { "x--x--x---------", "x--x--x-..x-x---", "x-----x---x-----", "x--x----x--x----" });
            case Styles::Afrobeat:  return anyOf (r, { "x..x..x...x.x...", "x-----x---x---x-", "x--x--..x--x--..", "..x-x---..x-x---", "x---..x-..x---x-" });
            case Styles::FunkBR:    return anyOf (r, { "x--x--x---x--x--", "x-x---x-x-x---x-", "x--x--x--x--x---", "x-----x-----x---" });
            case Styles::Caribe:    return anyOf (r, { "x--x-.x-x--x-.x-", "x-----x-x-----x-", "x-..x-x-x-..x-x-", "x--x--x-x---x---" });
            case Styles::Electronica: return anyOf (r, { "..x-..x-..x-..x-", "x-x-x-x-x-x-x-x-", "x--x--x--x--x-x-", "x---..x-x---..x-" });
            case Styles::RnB: case Styles::Balada: return anyOf (r, { "x-------x---x---", "x---------------", "x-----x-----x---", "x---------x-----" });
            default:                return anyOf (r, { "x-------x-------", "x-----x-x-------", "x---x---x---x---", "x-------x-----x-" });
        }
    }

    // Arpegio: en qué orden recorre las notas del acorde y cada cuántos pasos suena
    struct ArpDef { std::vector<int> order; int every; };
    ArpDef arpFor (int style, juce::Random& r)
    {
        static const std::vector<std::vector<int>> orders = { { 0, 1, 2 }, { 2, 1, 0 }, { 0, 1, 2, 1 }, { 0, 2, 3, 2 }, { 0, 2, 1, 3 }, { 3, 2, 1, 0 },
                                                             { 0, 1, 2, 3 }, { 0, 2, 4, 2 }, { 0, 3, 1, 4, 2 }, { 0, 0, 2, 1 }, { 4, 2, 3, 1, 2, 0 }, { 0, 1, 3, 2, 4, 3 } };
        ArpDef a;
        if (r.nextFloat() < 0.7f) a.order = orders[(size_t) r.nextInt ((int) orders.size())];
        else for (int i = 0, len = 3 + r.nextInt (6); i < len; ++i) a.order.push_back (r.nextInt (5));
        const bool fast = style == Styles::Trap || style == Styles::Electronica || style == Styles::Arpegio;
        a.every = fast ? 1 : (r.nextFloat() < 0.2f ? 3 : 2);
        return a;
    }
}

void MelodyGenerator::addChords (Pattern& p, const GeneratorSettings& s, juce::Random& r, const std::vector<int>& wanted)
{
    // grados de la escala desde la tónica
    std::vector<int> degrees;
    for (int i = 0; i < 12; ++i)
        if (s.allowed[(size_t) ((s.root + i) % 12)]) degrees.push_back (i);
    if (degrees.size() < 5) return;

    const auto prog = wanted.empty() ? pickProgression (p.styleId, s, r) : wanted;
    const char* rh = chordRhythmFor (p.styleId, r);
    const char* bassRh = bassRhythmFor (p.styleId, r);
    const auto arp = arpFor (p.styleId, r);
    const bool sevenths = p.styleId == Styles::RnB || p.styleId == Styles::Afrobeat || p.styleId == Styles::Balada || p.styleId == Styles::HipHop;
    const int n = (int) degrees.size();
    const int base = (s.baseOctave) * 12 + s.root; // una octava abajo de la melodía

    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    juce::StringArray nameList;

    const int chordsCount = chordCount (s);
    const int stepsPerChord = p.lengthSteps / chordsCount;
    p.barChordTones.assign ((size_t) chordsCount, {});

    for (int c = 0; c < chordsCount; ++c)
    {
        const int deg = prog[(size_t) (c % (int) prog.size())] % n;
        std::vector<int> tones;
        for (int k = 0; k < (sevenths ? 4 : 3); ++k)
        {
            const int idx = deg + 2 * k;
            tones.push_back (base + degrees[(size_t) (idx % n)] + 12 * (idx / n));
        }
        // inversión suave: mantener el acorde cerca del centro
        for (auto& t : tones) while (t > base + 14) t -= 12;
        std::sort (tones.begin(), tones.end());

        for (int t : tones) p.barChordTones[(size_t) c][(size_t) (t % 12)] = true;

        const int root = tones.empty() ? 0 : (base + degrees[(size_t) (deg % n)]) % 12;
        const int third = (degrees[(size_t) ((deg + 2) % n)] - degrees[(size_t) deg] + 12) % 12;
        nameList.add (juce::String (names[root]) + (third == 3 ? "m" : (third == 4 ? "" : "sus")) + (sevenths ? "7" : ""));

        const int start = c * stepsPerChord;
        // golpes del acorde dentro de su espacio
        for (int st = 0; st < stepsPerChord; ++st)
        {
            if (rh[st % 16] != 'x') continue;
            int len = 1;
            while (st + len < stepsPerChord && rh[(st + len) % 16] == '-') ++len;
            for (int t : tones)
                p.chords.push_back ({ t, (double) (start + st), (double) len, st == 0 ? 92 : 80 });
        }

        // ---- Bajo: la raíz del acorde (a veces la quinta o la octava) con el ritmo del estilo ----
        int bassRoot = base + degrees[(size_t) (deg % n)] - 12;
        while (bassRoot < 36) bassRoot += 12;
        while (bassRoot > 47) bassRoot -= 12;
        const int fifth = bassRoot + 7;
        const bool moves = p.styleId == Styles::Dembow || p.styleId == Styles::Caribe || p.styleId == Styles::Afrobeat
                           || p.styleId == Styles::FunkBR || p.styleId == Styles::Dancehall;
        int hit = 0;
        for (int st = 0; st < stepsPerChord; ++st)
        {
            if (bassRh[st % 16] != 'x') continue;
            int len = 1;
            while (st + len < stepsPerChord && bassRh[(st + len) % 16] == '-') ++len;
            int pitch = bassRoot;
            if (moves && hit > 0 && s.allowed[(size_t) (fifth % 12)] && r.nextFloat() < 0.3f) pitch = fifth;
            else if (hit > 0 && r.nextFloat() < 0.15f) pitch = bassRoot + 12;
            p.bass.push_back ({ pitch, (double) (start + st), (double) len, hit == 0 ? 104 : 92 });
            ++hit;
        }

        // ---- Arpegio con las notas del acorde, una octava arriba ----
        // la escalera del acorde: sus notas y las mismas una octava arriba
        const int size = (int) tones.size();
        int k = 0;
        for (int st = 0; st < stepsPerChord; st += arp.every)
        {
            const int o = arp.order[(size_t) (k++ % (int) arp.order.size())];
            p.arp.push_back ({ tones[(size_t) (o % size)] + 12 * (1 + o / size), (double) (start + st),
                               juce::jmin (arp.every * 0.9, (double) (stepsPerChord - st)), st % 4 == 0 ? 84 : 70 });
        }
    }
    p.chordNames = nameList.joinIntoString (" - ");
}

Pattern MelodyGenerator::applyFeel (const Pattern& in, float swing, float humanize)
{
    if (swing <= 0.001f && humanize <= 0.001f) return in;
    Pattern p = in;
    auto feel = [&] (std::vector<MelodyNote>& notes, int salt)
    {
        for (size_t i = 0; i < notes.size(); ++i)
        {
            auto& n = notes[i];
            juce::Random r ((juce::int64) (n.pitch * 7919 + (int) (n.start * 4) * 104729 + salt));
            // swing: las notas en el "y" (pasos impares) se retrasan
            const double frac = n.start - std::floor (n.start);
            if (frac < 0.01 && ((int) std::floor (n.start)) % 2 == 1)
                n.start += swing * 0.5;
            if (humanize > 0.0f)
            {
                n.start = juce::jmax (0.0, n.start + (r.nextFloat() - 0.5f) * humanize * 0.25f);
                n.velocity = juce::jlimit (30, 127, n.velocity + (int) ((r.nextFloat() - 0.5f) * humanize * 40.0f));
                n.length = juce::jmax (0.25, n.length * (1.0 - r.nextFloat() * humanize * 0.15));
            }
            n.start = juce::jmin (n.start, (double) p.lengthSteps - 0.25);
            n.length = juce::jmin (n.length, p.lengthSteps - n.start);
        }
    };
    feel (p.notes, 1);
    feel (p.chords, 2);
    feel (p.bass, 3);
    feel (p.arp, 4);
    return p;
}

juce::StringArray Styles::names()
{
    juce::StringArray n;
    for (auto& s : styles()) n.add (s.name);
    n.add ("Sorpresa (mezcla)");
    return n;
}

namespace
{
    constexpr int lowestPitch = 36, highestPitch = 96;   // lo que cabe en el piano roll

    // Todo lo que comparten generate() y remix(): escala limpia, notas disponibles y acordes que guían.
    struct Setup
    {
        GeneratorSettings s;
        std::vector<int> fullPool, pool;
        std::vector<Mask> chords;
        std::vector<int> progression;
        int styleId = 0, perOctave = 7, rootPitch = 60;
    };

    Setup prepare (const GeneratorSettings& input, juce::Random& r, bool wholeScale)
    {
        Setup u;
        u.s = input;
        auto& s = u.s;
        if (countNotes (s.allowed) == 0) s.allowed.fill (true);
        // con dos escalas juntas o la cromática hay demasiadas notas: cada melodía usa una escala de las que caben ahí
        if (! wholeScale && (countNotes (s.allowed) > 8 || (countNotes (s.allowed) == 8 && r.nextBool())))
        {
            const auto inside = scalesInside (s.allowed, s.root, 6, 7);
            if (! inside.empty()) s.allowed = inside[(size_t) r.nextInt ((int) inside.size())];
        }

        u.styleId = s.style;
        if (u.styleId < 0 || u.styleId >= (int) styles().size()) u.styleId = r.nextInt ((int) styles().size());

        u.rootPitch = (s.baseOctave + 1) * 12 + s.root;
        const int low = juce::jmax (lowestPitch, u.rootPitch - 12), high = juce::jmin (highestPitch, u.rootPitch + 24);
        u.fullPool = buildPool (s.allowed, low, high);
        const auto palette = wholeScale || styles()[(size_t) u.styleId].arpeggio ? s.allowed : pickPalette (s.allowed, s.root, r);
        u.pool = buildPool (palette, low, high);
        u.perOctave = juce::jmax (1, countNotes (palette));

        u.progression = pickProgression (u.styleId, s, r);
        u.chords = chordMasks (s, u.progression);
        return u;
    }

    // Qué tan "bonita" es: ni pegada en una nota ni brincando como loca.
    bool soundsFine (const Pattern& p, float jumps)
    {
        if (p.notes.size() < 2) return false;
        std::map<int, int> uses;
        int lo = 127, hi = 0, bigLeaps = 0, most = 0;
        for (size_t i = 0; i < p.notes.size(); ++i)
        {
            const int n = p.notes[i].pitch;
            most = juce::jmax (most, ++uses[n]);
            lo = juce::jmin (lo, n); hi = juce::jmax (hi, n);
            if (i > 0 && std::abs (n - p.notes[i - 1].pitch) > 9) ++bigLeaps;
        }
        const float total = (float) p.notes.size();
        return hi - lo >= 3 && hi - lo <= 20 + (int) (jumps * 8.0f)
            && (float) most / total <= 0.62f && (float) bigLeaps / total <= 0.10f + jumps * 0.2f
            && (uses.size() >= 3 || p.notes.size() < 5);
    }

    Pattern generateOnce (const GeneratorSettings& input, juce::Random& r)
    {
        const auto u = prepare (input, r, false);
        const auto& s = u.s;
        const auto& st = styles()[(size_t) u.styleId];
        Pattern p;
        p.styleId = u.styleId;
        p.lengthSteps = 16 * s.bars;
        if (u.pool.empty()) return p;

        const int contour = r.nextInt (numContours);
        Ctx c { s, st, u.styleId, u.pool, u.chords, 0, 0, contour, u.perOctave, p.lengthSteps, r };
        c.centerIdx = juce::jlimit (0, (int) u.pool.size() - 1, nearestIndex (u.pool, u.rootPitch) + st.registerShift * juce::jmax (1, u.perOctave / 3) + r.nextInt (4));
        c.span = juce::jmax (2, (int) std::round (u.perOctave * (0.5f + s.jumps * 0.6f) * (0.75f + r.nextFloat() * 0.6f)));

        // Forma de la frase: motivos de un compás o de medio compás (con tu ritmo, siempre compases completos)
        const bool halfBars = ! s.useRhythm && (s.bars == 1 || (s.bars == 2 && r.nextFloat() < 0.4f)) && ! (s.bars == 1 && r.nextFloat() < 0.4f);
        const int unitSteps = halfBars ? 8 : 16;
        const int units = p.lengthSteps / unitSteps;
        const int numForms = (int) (sizeof (structures) / sizeof (structures[0]));
        const juce::String form = structures[r.nextInt (numForms)];
        // con 8 compases, la segunda mitad a veces usa otra forma con los mismos motivos
        const juce::String form2 = r.nextBool() ? form : juce::String (structures[r.nextInt (numForms)]);
        auto lettersOf = [] (const juce::String& f) { juce::String l; for (auto ch : f) if (ch != '\'') l << juce::String::charToString (ch); return l; };
        const auto letters = lettersOf (form), letters2 = lettersOf (form2);

        const int mainIdea = pickIdea (st, r);
        const LengthMode mainLengths = r.nextFloat() < 0.75f ? st.lengths : (LengthMode) r.nextInt (3);

        std::map<juce::juce_wchar, std::vector<MelodyNote>> motifs;
        int idx = clampIdx (c, c.centerIdx - 1 + r.nextInt (4));

        for (int n = 0; n < units; ++n)
        {
            const auto& ls = n < 4 ? letters : letters2;
            const auto letter = ls[juce::jmin (n % 4, ls.length() - 1)];
            const int unitStart = n * unitSteps;
            std::vector<MelodyNote> notes;

            auto it = motifs.find (letter);
            if (it == motifs.end())
            {
                // el motivo principal usa la idea principal; los demás pueden contrastar
                const int idea = letter == 'A' || r.nextFloat() < 0.4f ? mainIdea : pickIdea (st, r);
                notes = makeMotif (c, idea, r.nextFloat() < 0.85f ? mainLengths : (LengthMode) r.nextInt (3), unitStart, unitSteps, idx);
                if (! s.useRhythm && r.nextFloat() < st.rolls) addRoll (c, notes, unitSteps);
                motifs[letter] = notes;
            }
            else
            {
                int kind = r.nextInt (numTransforms);
                if (n < 4 && form.indexOfChar ('\'') < 0 && r.nextFloat() < 0.35f) kind = 0;   // a veces repetir igualito
                if (n >= 4) kind = 1 + r.nextInt (numTransforms - 1);                          // segunda mitad: más cambios
                notes = transform (c, it->second, kind, unitStart);
                if (st.arpeggio) for (auto& x : notes) x.pitch = u.pool[(size_t) toChord (c, nearestIndex (u.pool, x.pitch), unitStart + x.start)];
                if (! notes.empty()) idx = nearestIndex (u.pool, notes.back().pitch);
            }

            for (auto& x : notes) x.start += unitStart;
            if (n == units - 1) landOnRoot (notes, u.fullPool, s.root, p.lengthSteps);
            p.notes.insert (p.notes.end(), notes.begin(), notes.end());
        }

        p.description = juce::String (st.name) + "  |  " + ideaNames[mainIdea] + "  |  " + contourNames[contour] + "  |  forma " + form;

        if (s.withChords)
        {
            MelodyGenerator::addChords (p, s, r, u.progression);
            // la melodía se acomoda a los acordes: en los tiempos fuertes usa notas del acorde
            if (! p.barChordTones.empty())
            {
                const int per = p.lengthSteps / (int) p.barChordTones.size();
                for (size_t i = 0; i + 1 < p.notes.size(); ++i)
                {
                    auto& n = p.notes[i];
                    if (((int) n.start) % 8 != 0) continue;
                    const auto& ct = p.barChordTones[(size_t) juce::jlimit (0, (int) p.barChordTones.size() - 1, (int) n.start / per)];
                    if (ct[(size_t) (n.pitch % 12)]) continue;
                    const int near = nearestIndex (u.fullPool, n.pitch);
                    for (int d : { 1, -1, 2, -2 })
                    {
                        const int j = juce::jlimit (0, (int) u.fullPool.size() - 1, near + d);
                        if (ct[(size_t) (u.fullPool[(size_t) j] % 12)]) { n.pitch = u.fullPool[(size_t) j]; break; }
                    }
                }
            }
            p.description << "  |  " << p.chordNames;
        }
        return p;
    }

    using NoteLists = std::vector<const std::vector<MelodyNote>*>;

    float closest (const Pattern& p, const NoteLists& avoid)
    {
        float worst = 0.0f;
        for (auto* a : avoid) worst = juce::jmax (worst, MelodyGenerator::similarity (p.notes, *a));
        return worst;
    }

    // Prueba varias y se queda con la primera que suene bien y no se parezca a las que ya salieron.
    template <typename Make>
    Pattern pickFresh (Make&& make, float jumps, const NoteLists& avoid, float maxSimilar, int tries)
    {
        Pattern best;
        float bestScore = 1.0e9f;
        for (int t = 0; t < tries; ++t)
        {
            auto p = make();
            const float similar = closest (p, avoid);
            const bool fine = soundsFine (p, jumps);
            if (fine && similar <= maxSimilar) return p;
            const float score = similar + (fine ? 0.0f : 0.6f) + (p.notes.empty() ? 10.0f : 0.0f);
            if (score < bestScore) { bestScore = score; best = std::move (p); }
        }
        return best;
    }
}

float MelodyGenerator::similarity (const std::vector<MelodyNote>& a, const std::vector<MelodyNote>& b)
{
    if (a.empty() || b.empty()) return 0.0f;
    // las dos listas van en orden de tiempo: se cuentan los golpes que caen juntos y si el dibujo es el mismo
    const int shift = b.front().pitch - a.front().pitch;
    size_t i = 0, j = 0;
    int together = 0, samePitch = 0;
    while (i < a.size() && j < b.size())
    {
        const double d = a[i].start - b[j].start;
        if (std::abs (d) < 0.2) { ++together; samePitch += b[j].pitch - a[i].pitch == shift; ++i; ++j; }
        else if (d < 0) ++i;
        else ++j;
    }
    if (together == 0) return 0.0f;
    const float rhythm = (float) together / (float) (a.size() + b.size() - (size_t) together);
    return rhythm * (0.4f + 0.6f * (float) samePitch / (float) together);
}

Pattern MelodyGenerator::generate (const GeneratorSettings& s, juce::int64 seed, const NoteLists& avoid)
{
    juce::Random r (scramble (seed));
    return pickFresh ([&] { return generateOnce (s, r); }, s.jumps, avoid, s.useRhythm ? 0.8f : 0.5f, 12);
}

Pattern MelodyGenerator::remix (const Pattern& source, const GeneratorSettings& input, Remix what, float amount,
                                juce::int64 seed, const NoteLists& avoid)
{
    if (source.notes.empty()) return source;
    juce::Random r (scramble (seed));
    auto settings = input;
    settings.useRhythm = false;       // aquí el ritmo sale de la melodía (o es nuevo a propósito)
    settings.style = source.styleId;
    settings.bars = juce::jmax (1, source.lengthSteps / 16);

    auto original = source.notes;
    std::stable_sort (original.begin(), original.end(), [] (const MelodyNote& x, const MelodyNote& y) { return x.start < y.start; });
    int lo = 127, hi = 0;
    double sum = 0.0;
    for (auto& n : original) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); sum += n.pitch; }

    // un proyecto guardado no trae las notas de cada acorde: se leen de los acordes mismos
    std::vector<Mask> heard ((size_t) settings.bars, Mask {});
    for (auto& n : source.chords)
        heard[(size_t) juce::jlimit (0, settings.bars - 1, (int) n.start / 16)][(size_t) (n.pitch % 12)] = true;

    auto once = [&]
    {
        auto u = prepare (settings, r, true);
        const auto& s = u.s;
        const auto& st = styles()[(size_t) u.styleId];
        // se queda en la misma zona del piano que la original
        int low = juce::jmax (juce::jmin (lo, lowestPitch), lo - 5), high = juce::jmin (juce::jmax (hi, highestPitch), hi + 5);
        if (high - low < 12) { if (low + 12 <= highestPitch) high = low + 12; else low = high - 12; }   // que quepa la tónica
        const auto pool = buildPool (s.allowed, low, high);
        if (pool.empty()) return source;
        // si la melodía ya trae acordes, esos mandan
        const auto chords = ! source.barChordTones.empty() ? source.barChordTones : (source.chords.empty() ? u.chords : heard);
        Ctx c { s, st, u.styleId, pool, chords, nearestIndex (pool, (int) std::round (sum / (double) original.size())), 0,
                r.nextInt (numContours), u.perOctave, source.lengthSteps, r };
        c.span = juce::jmax (2, juce::jmax (nearestIndex (pool, hi) - c.centerIdx, c.centerIdx - nearestIndex (pool, lo)));

        const int bars = juce::jmax (1, (source.lengthSteps + 15) / 16);
        std::vector<std::vector<MelodyNote>> bar ((size_t) bars);
        for (auto n : original)
        {
            const int b = juce::jlimit (0, bars - 1, (int) n.start / 16);
            n.start -= b * 16;
            n.pitch = pool[(size_t) nearestIndex (pool, n.pitch)];
            bar[(size_t) b].push_back (n);
        }

        Pattern p = source;
        p.notes.clear();
        juce::String label;
        int idx = nearestIndex (pool, original.front().pitch);

        // los compases que eran iguales siguen siendo iguales, para que la melodía no pierda su forma
        std::map<juce::String, std::vector<MelodyNote>> done;
        const int sure = r.nextInt (bars);
        for (int b = 0; b < bars; ++b)
        {
            auto& m = bar[(size_t) b];
            if (m.empty()) continue;
            const int unitStart = b * 16;
            juce::String key;
            for (auto& n : m) key << juce::roundToInt (n.start * 4) << (what == Remix::Ritmo ? "," : ":" + juce::String (n.pitch) + ",");

            if (what == Remix::Variar)
            {
                label = "variacion";
                if (b == sure || r.nextFloat() < 0.35f + amount * 0.6f) m = transform (c, m, 1 + r.nextInt (numTransforms - 1), unitStart);
                if (r.nextFloat() < amount - 0.25f) m = transform (c, m, 1 + r.nextInt (numTransforms - 1), unitStart);
                if (r.nextFloat() < amount * 0.35f) m = makeMotif (c, pickIdea (st, r), st.lengths, unitStart, 16, idx);
            }
            else if (what == Remix::Ritmo)
            {
                label = "otro ritmo";
                if (done.count (key) == 0)
                {
                    // más o menos la misma cantidad de notas, en otros lugares
                    auto fresh = RhythmIdeas::make (u.styleId, juce::jlimit (0.0f, 1.0f, s.density + (r.nextFloat() - 0.5f) * 0.5f), r);
                    std::vector<MelodyNote> on;
                    for (int i = 0; i < 16; ++i) if (fresh[(size_t) i]) on.push_back ({ 0, (double) i, 1.0, i % 4 == 0 ? 110 : 88 });
                    for (size_t k = 0; k < on.size(); ++k)
                    {
                        const double gap = (k + 1 < on.size() ? on[k + 1].start : 16.0) - on[k].start;
                        on[k].length = st.lengths == Short ? juce::jmin (gap, 1.0 + r.nextInt (2)) : juce::jmin (gap, st.lengths == Long ? 8.0 : 4.0);
                    }
                    done[key] = on;
                }
                auto on = done[key];
                for (size_t k = 0; k < on.size(); ++k)
                    on[k].pitch = m[on.size() <= m.size() ? k * m.size() / on.size() : k % m.size()].pitch;
                m = on;
            }
            else
            {
                label = "otras notas";
                auto it = done.find (key);
                if (it != done.end()) m = transform (c, it->second, r.nextBool() ? 0 : 6, unitStart);
                else
                {
                    std::vector<double> at;
                    for (auto& n : m) at.push_back (unitStart + n.start);
                    const int idea = pickIdea (st, r);
                    const auto line = makeLine (c, idea, at, 16, idx);
                    for (size_t k = 0; k < m.size(); ++k) m[k].pitch = pool[(size_t) line[k]];
                    done[key] = m;
                }
            }
            for (auto n : m)
            {
                n.start += unitStart;
                n.length = juce::jmin (n.length, (double) source.lengthSteps - n.start);
                if (n.length > 0.0) p.notes.push_back (n);
            }
        }
        landOnRoot (p.notes, pool, s.root, source.lengthSteps);
        p.description = juce::String (st.name) + "  |  " + label + (source.chordNames.isNotEmpty() ? "  |  " + source.chordNames : juce::String());
        return p;
    };
    return pickFresh (once, input.jumps, avoid, what == Remix::Variar ? 0.9f : 0.6f, 10);
}

juce::MemoryBlock MelodyGenerator::midiForClipboard (const Pattern& p, double bpm, int what)
{
    constexpr double ticksPerStep = 240.0;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);

    // si dos capas tocan la misma nota al mismo tiempo queda una sola: encimadas se cortarían entre ellas
    std::vector<MelodyNote> notes;
    for (int l = 0; l < Pattern::numLayers; ++l)
        if (what == 0 || what == l + 1) notes.insert (notes.end(), p.layer (l).begin(), p.layer (l).end());
    if (notes.empty()) return {};
    std::sort (notes.begin(), notes.end(), [] (const MelodyNote& a, const MelodyNote& b) { return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start; });
    std::vector<MelodyNote> clean;
    for (const auto& n : notes)
    {
        if (! clean.empty() && clean.back().pitch == n.pitch && clean.back().start + clean.back().length > n.start + 0.001)
        {
            auto& last = clean.back();
            if (n.start - last.start < 0.5) { last.length = juce::jmax (last.length, n.length); continue; }
            last.length = n.start - last.start;
        }
        clean.push_back (n);
    }
    for (const auto& n : clean)
    {
        const double on = std::round (n.start * ticksPerStep);
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), juce::jmax (on + 1, std::round ((n.start + n.length) * ticksPerStep) - 1));
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
    seq.sort();
    seq.updateMatchedPairs();

    auto toBytes = [] (const juce::MidiMessageSequence& track)
    {
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (960);
        mf.addTrack (track);
        juce::MemoryOutputStream out;
        return mf.writeTo (out, 0) ? out.getMemoryBlock() : juce::MemoryBlock();
    };
    // Windows puede redondear el tamaño de lo copiado y dejar bytes de más al final, que no son MIDI.
    // Un texto de relleno (4 bytes + letras) deja el tamaño justo en un múltiplo de 16.
    const int spare = (int) ((toBytes (seq).getSize() + 4) % 16);
    seq.addEvent (juce::MidiMessage::textMetaEvent (1, juce::String::repeatedString (" ", (16 - spare) % 16)), 0);
    seq.sort();
    return toBytes (seq);
}

bool MelodyGenerator::writeMidiFile (const Pattern& p, double bpm, const juce::File& file, int what)
{
    constexpr int ppq = 960;
    constexpr double ticksPerStep = ppq / 4.0;

    auto makeTrack = [&] (const std::vector<MelodyNote>& notes, const juce::String& name, bool tempo)
    {
        juce::MidiMessageSequence seq;
        if (tempo)
        {
            seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
            seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
        }
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0);
        for (const auto& n : notes)
        {
            const double on = std::round (n.start * ticksPerStep);
            const double off = std::round ((n.start + n.length) * ticksPerStep) - 1;
            seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
            seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), juce::jmax (on + 1, off));
        }
        seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
        seq.sort();
        seq.updateMatchedPairs();
        return seq;
    };

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    bool first = true;
    for (int l = 0; l < Pattern::numLayers; ++l)
    {
        if (what != 0 && what != l + 1) continue;
        if (l > 0 && p.layer (l).empty()) continue;
        mf.addTrack (makeTrack (p.layer (l), juce::String ("MonoBoy-Lab ") + Pattern::layerName (l), first));
        first = false;
    }
    if (mf.getNumTracks() == 0) return false;

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
        return false;
    return mf.writeTo (out, 1);
}
