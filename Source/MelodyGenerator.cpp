#include "MelodyGenerator.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>

namespace
{
    // Lista de todas las notas MIDI permitidas en un rango.
    std::vector<int> buildPool (const GeneratorSettings& s, int low, int high)
    {
        std::vector<int> pool;
        for (int n = low; n <= high; ++n)
            if (s.allowed[(size_t) (n % 12)])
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

    // Ritmo de un compás (16 pasos).
    std::array<bool, 16> makeBarRhythm (const GeneratorSettings& s, juce::Random& r)
    {
        std::array<bool, 16> bar {};

        bool hasUserRhythm = false;
        for (bool b : s.rhythm) hasUserRhythm |= b;

        if (s.useRhythm && hasUserRhythm)
        {
            bar = s.rhythm;
            // pequeñas variaciones para que no todas las variaciones sean iguales
            for (int i = 0; i < 16; ++i)
                if (r.nextFloat() < s.rhythmFreedom * 0.5f)
                    bar[(size_t) i] = ! bar[(size_t) i];
            bar[0] = bar[0] || s.rhythm[0];
            return bar;
        }

        // Ritmo automático: los tiempos fuertes tienen más probabilidad.
        static const float weight[16] = { 1.0f, 0.25f, 0.5f, 0.3f, 0.8f, 0.25f, 0.5f, 0.35f,
                                          0.9f, 0.25f, 0.5f, 0.3f, 0.8f, 0.3f, 0.55f, 0.35f };
        const float d = 0.15f + s.density * 0.85f;
        for (int i = 0; i < 16; ++i)
            bar[(size_t) i] = r.nextFloat() < weight[i] * d * 1.2f;

        int count = 0;
        for (bool b : bar) count += b ? 1 : 0;
        if (count < 2) { bar[0] = true; bar[8] = true; }
        return bar;
    }

    // Un paso melódico: decide cuánto subir o bajar dentro de la escala.
    int stepSize (const GeneratorSettings& s, juce::Random& r)
    {
        const float x = r.nextFloat();
        const float leap = 0.08f + s.jumps * 0.45f;
        int size;
        if (x < 0.12f)               size = 0;               // repetir nota
        else if (x < 1.0f - leap)    size = 1 + r.nextInt (2); // paso cercano (1-2 grados)
        else                         size = 3 + r.nextInt (1 + (int) (s.jumps * 4.0f)); // salto
        return r.nextBool() ? size : -size;
    }

    std::vector<MelodyNote> makeBar (const GeneratorSettings& s, const std::array<bool, 16>& rhythm,
                                     const std::vector<int>& pool, int& idx, int centerIdx,
                                     juce::Random& r, int barOffset)
    {
        std::vector<MelodyNote> notes;
        std::vector<int> onsets;
        for (int i = 0; i < 16; ++i)
            if (rhythm[(size_t) i]) onsets.push_back (i);

        for (size_t k = 0; k < onsets.size(); ++k)
        {
            const int on = onsets[k];
            const int next = (k + 1 < onsets.size()) ? onsets[k + 1] : 16;
            int len = std::min (next - on, 4);
            if (len > 1 && r.nextFloat() < 0.25f) len -= 1; // a veces más cortita (staccato)

            int st = stepSize (s, r);
            // Si se aleja mucho del centro, empuja de regreso (las melodías "respiran").
            const int dist = idx - centerIdx;
            if (std::abs (dist) > 4 + (int) (s.jumps * 4.0f))
                st = dist > 0 ? -std::abs (st == 0 ? 1 : st) : std::abs (st == 0 ? 1 : st);

            idx = juce::jlimit (0, (int) pool.size() - 1, idx + st);

            MelodyNote n;
            n.pitch = pool[(size_t) idx];
            n.start = barOffset + on;
            n.length = len;
            n.velocity = (on % 4 == 0) ? 105 + r.nextInt (15) : 80 + r.nextInt (20);
            notes.push_back (n);
        }
        return notes;
    }
}

Pattern MelodyGenerator::generate (const GeneratorSettings& s, juce::int64 seed)
{
    juce::Random r (seed);
    Pattern p;
    p.lengthSteps = 16 * s.bars;

    bool anyAllowed = false;
    for (bool b : s.allowed) anyAllowed |= b;
    GeneratorSettings settings = s;
    if (! anyAllowed)
        settings.allowed.fill (true);

    const int rootPitch = (s.baseOctave + 1) * 12 + s.root;
    const auto pool = buildPool (settings, rootPitch - 12, rootPitch + 19);
    if (pool.empty())
        return p;

    const int centerIdx = nearestIndex (pool, rootPitch + 4);
    int idx = nearestIndex (pool, rootPitch);

    // Estructura tipo "pregunta y respuesta": A A' A B (o A B para 2 compases)
    const auto rhythmA = makeBarRhythm (settings, r);
    const auto rhythmB = makeBarRhythm (settings, r);
    const int startIdx = idx;
    auto barA = makeBar (settings, rhythmA, pool, idx, centerIdx, r, 0);

    for (int bar = 0; bar < s.bars; ++bar)
    {
        const int offset = bar * 16;
        const int pos = bar % 4;
        std::vector<MelodyNote> notes;

        if (bar == 0)
        {
            notes = barA;
        }
        else if (pos == 2 || (pos == 1 && r.nextFloat() < 0.5f))
        {
            // Repite la idea principal, con algún cambio pequeño
            notes = barA;
            const int shift = (pos == 2) ? 0 : (r.nextBool() ? 1 : -1);
            for (auto& n : notes)
            {
                int i = nearestIndex (pool, n.pitch) + shift;
                if (r.nextFloat() < 0.2f) i += r.nextBool() ? 1 : -1;
                n.pitch = pool[(size_t) juce::jlimit (0, (int) pool.size() - 1, i)];
                n.start += offset;
            }
            if (! notes.empty()) idx = nearestIndex (pool, notes.back().pitch);
        }
        else
        {
            idx = (pos == 3) ? idx : juce::jlimit (0, (int) pool.size() - 1, startIdx + (r.nextBool() ? 2 : -1));
            notes = makeBar (settings, (pos == 3 || pos == 1) ? rhythmB : rhythmA, pool, idx, centerIdx, r, offset);
        }

        // La última nota de la melodía cae en la tónica para que suene "terminada".
        if (bar == s.bars - 1 && ! notes.empty())
        {
            const int lastPitch = notes.back().pitch;
            int best = lastPitch, bestDist = 1000;
            for (int n : pool)
                if (n % 12 == s.root && std::abs (n - lastPitch) < bestDist) { best = n; bestDist = std::abs (n - lastPitch); }
            notes.back().pitch = best;
            notes.back().length = std::max (notes.back().length, std::min (4.0, offset + 16.0 - notes.back().start));
        }

        p.notes.insert (p.notes.end(), notes.begin(), notes.end());
    }

    return p;
}

bool MelodyGenerator::writeMidiFile (const Pattern& p, double bpm, const juce::File& file)
{
    constexpr int ppq = 960;
    constexpr int ticksPerStep = ppq / 4;

    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Escala Lab"), 0);

    for (const auto& n : p.notes)
    {
        const double on = n.start * ticksPerStep;
        const double off = (n.start + n.length) * ticksPerStep - 1;
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
    seq.sort();
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
        return false;
    return mf.writeTo (out, 1);
}
