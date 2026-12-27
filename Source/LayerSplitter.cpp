#include "LayerSplitter.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <map>
#include <set>

namespace
{
    using Notes = std::vector<MelodyNote>;

    bool isBassProgram (int p)  { return p >= 32 && p <= 39; }
    bool isVoiceProgram (int p) { return p >= 52 && p <= 54; }
    bool isLeadProgram (int p)  { return (p >= 56 && p <= 87) || p == 40 || p == 41; }   // vientos, violín y leads

    void sortNotes (Notes& v)
    {
        std::sort (v.begin(), v.end(), [] (const MelodyNote& a, const MelodyNote& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    }

    // ¿Estas notas sueltas suenan como arpegio? Parejas en el tiempo, a saltos y repitiendo pocas notas.
    bool looksLikeArpeggio (const Notes& v)
    {
        if (v.size() < 6) return false;
        std::map<int, int> gaps;
        std::set<int> pitchClasses;
        int leaps = 0, turns = 0;
        for (size_t i = 0; i < v.size(); ++i)
        {
            pitchClasses.insert (v[i].pitch % 12);
            if (i == 0) continue;
            ++gaps[(int) std::lround (v[i].start - v[i - 1].start)];
            if (std::abs (v[i].pitch - v[i - 1].pitch) >= 3) ++leaps;
            ++turns;
        }
        const auto common = std::max_element (gaps.begin(), gaps.end(), [] (auto& a, auto& b) { return a.second < b.second; });
        return common->first >= 1 && common->first <= 3
            && common->second >= turns * 0.75 && leaps >= turns * 0.7 && pitchClasses.size() <= 5;
    }

    // Una sola nota a la vez: si dos empiezan juntas gana la más aguda, y ninguna pisa a la siguiente.
    Notes monophonic (Notes v)
    {
        sortNotes (v);
        Notes out;
        for (const auto& n : v)
        {
            if (! out.empty() && out.back().start == n.start) out.back() = n;
            else out.push_back (n);
        }
        for (size_t i = 0; i + 1 < out.size(); ++i) out[i].length = juce::jmin (out[i].length, out[i + 1].start - out[i].start);
        return out;
    }

    void append (Notes& to, const Notes& from) { to.insert (to.end(), from.begin(), from.end()); }
}

Pattern LayerSplitter::split (const MidiTranscriber::Result& r, const SplitOptions& opt)
{
    Pattern p;
    const int bars = juce::jlimit (1, 16, opt.bars), total = bars * 16;
    p.lengthSteps = total;
    const double stepSec = 15.0 / juce::jlimit (30.0, 300.0, opt.bpm);

    // ---- 1. Notas de cada instrumento, acomodadas a 1/16 ----
    std::vector<Notes> tracks (r.tracks.size());
    for (const auto& n : r.notes)
    {
        if (r.tracks[(size_t) n.track].isDrum) continue;
        const double s = std::round (n.start / stepSec), e = std::round (n.end / stepSec);
        if (s < 0 || s >= total) continue;
        MelodyNote m { n.pitch, s, juce::jlimit (1.0, total - s, e - s), juce::jlimit (50, 120, n.velocity) };
        auto& t = tracks[(size_t) n.track];
        const auto same = std::find_if (t.begin(), t.end(), [&] (const MelodyNote& o) { return o.pitch == m.pitch && o.start == m.start; });
        if (same != t.end()) same->length = juce::jmax (same->length, m.length);
        else t.push_back (m);
    }

    if (opt.everythingIsBass)
    {
        for (const auto& t : tracks) append (p.bass, t);
        // si suenan dos a la vez, el bajo es la de abajo
        for (auto& n : p.bass) n.pitch = -n.pitch;
        p.bass = monophonic (p.bass);
        for (auto& n : p.bass) n.pitch = -n.pitch;
        return p;
    }

    // ---- 2. Bajo ----
    bool hasBass = false;
    for (size_t t = 0; t < tracks.size(); ++t)
        if (isBassProgram (r.tracks[t].program) && ! tracks[t].empty()) { hasBass = true; append (p.bass, tracks[t]); tracks[t].clear(); }
    if (! hasBass)
        for (auto& t : tracks)   // sin instrumento de bajo: lo que está por debajo de Do3
        {
            const auto low = std::stable_partition (t.begin(), t.end(), [] (const MelodyNote& n) { return n.pitch >= 48; });
            p.bass.insert (p.bass.end(), low, t.end());
            t.erase (low, t.end());
        }

    // ---- 3. En cada instrumento: juntas = acordes, de una en una = melodía o arpegio ----
    struct Line { Notes notes; bool lead; };
    std::vector<Line> lines;
    for (size_t t = 0; t < tracks.size(); ++t)
    {
        auto& v = tracks[t];
        if (v.empty()) continue;
        sortNotes (v);
        if (isVoiceProgram (r.tracks[t].program))
        {
            if (! opt.melodyIsApart) append (p.notes, v);
            continue;
        }
        Notes single;
        for (size_t i = 0; i < v.size();)
        {
            size_t j = i;
            while (j < v.size() && v[j].start == v[i].start) ++j;
            const auto count = j - i;
            // la nota de hasta arriba, lejos de las demás, es la melodía tocada encima del acorde
            const bool topApart = count >= 4 && v[j - 1].pitch - v[j - 2].pitch >= 7;
            const size_t chordEnd = topApart ? j - 1 : j;
            if (count == 1) single.push_back (v[i]);
            else for (size_t k = i; k < chordEnd; ++k) p.chords.push_back (v[k]);
            if (topApart) single.push_back (v[j - 1]);
            i = j;
        }
        // cada par de compases se decide aparte: un instrumento puede cambiar de arpegio a melodía
        Notes melodic;
        for (int b = 0; b < bars; b += 2)
        {
            Notes part;
            for (const auto& n : single) if (n.start >= b * 16 && n.start < (b + 2) * 16) part.push_back (n);
            append (looksLikeArpeggio (part) ? p.arp : melodic, part);
        }
        if (! melodic.empty()) lines.push_back ({ melodic, isLeadProgram (r.tracks[t].program) });
    }

    // ---- 4. La melodía: el instrumento solista, o la línea con más notas y más aguda ----
    if (opt.melodyIsApart || ! p.notes.empty())
        for (const auto& l : lines) append (p.arp, l.notes);
    else if (! lines.empty())
    {
        auto weight = [] (const Line& l)
        {
            double pitch = 0; for (const auto& n : l.notes) pitch += n.pitch;
            return (l.lead ? 2.0 : 1.0) * (double) l.notes.size() * (pitch / (double) l.notes.size() - 40.0);
        };
        const auto best = std::max_element (lines.begin(), lines.end(), [&] (const Line& a, const Line& b) { return weight (a) < weight (b); });
        for (auto l = lines.begin(); l != lines.end(); ++l) append (l == best ? p.notes : p.arp, l->notes);
    }

    // ---- 5. Detalles ----
    p.notes = monophonic (p.notes);
    auto inRange = [] (Notes& v, int lo, int hi) { for (auto& n : v) { while (n.pitch < lo) n.pitch += 12; while (n.pitch > hi) n.pitch -= 12; } };
    inRange (p.notes, 36, 96); inRange (p.chords, 36, 96); inRange (p.arp, 36, 96); inRange (p.bass, 36, 96);
    sortNotes (p.chords); sortNotes (p.arp); sortNotes (p.bass);
    return p;
}

LayerSplitter::Grid LayerSplitter::findGrid (const MidiTranscriber::Result& r, double bpm, double guess)
{
    Grid g { guess, bpm };
    std::vector<MidiTranscriber::Note> v;
    for (const auto& n : r.notes) if (! r.tracks[(size_t) n.track].isDrum) v.push_back (n);
    if (v.size() < 8) return g;

    // ---- Tempo fino y posición de la cuadrícula de 1/16: donde caen más notas ----
    std::complex<double> best;
    double bestScore = -1.0;
    for (int i = -20; i <= 20; ++i)
    {
        const double b = bpm * (1.0 + i * 0.0005), step = 15.0 / b;
        std::complex<double> z;
        for (const auto& n : v) z += std::polar (1.0, juce::MathConstants<double>::twoPi * (n.start - guess) / step);
        const double score = std::abs (z) / (double) v.size() - 0.001 * std::abs (i);   // si da igual, se queda con el tempo original
        if (score > bestScore) { bestScore = score; best = z; g.bpm = b; }
    }
    const double step = 15.0 / g.bpm;
    const double origin = guess + std::arg (best) / juce::MathConstants<double>::twoPi * step;

    // ---- El "uno": donde cambian los acordes y empiezan las notas más largas y graves ----
    struct Placed { int step; double length; int pitchClass; double weight; };
    std::vector<Placed> placed;
    int lastStep = 0;
    for (const auto& n : v)
    {
        const double len = juce::jlimit (0.5, 16.0, (n.end - n.start) / step);
        placed.push_back ({ (int) std::lround ((n.start - origin) / step), len, n.pitch % 12, std::sqrt (len) * (n.pitch < 48 ? 2.0 : 1.0) });
        lastStep = juce::jmax (lastStep, placed.back().step);
    }
    double top = -1.0;
    int bestShift = 0;
    for (int k = -8; k < 8; ++k)
    {
        double onBeat = 0, all = 0;
        std::map<int, std::array<double, 12>> bars;
        for (const auto& n : placed)
        {
            const int pos = n.step - k, inBar = ((pos % 16) + 16) % 16;
            onBeat += n.weight * (inBar == 0 ? 1.0 : inBar == 8 ? 0.4 : inBar % 4 == 0 ? 0.3 : 0.0);
            all += n.weight;
            // cada nota cuenta en los compases que toca
            for (double s = pos, left = n.length; left > 0;)
            {
                const int bar = (int) std::floor (s / 16.0);
                const double here = juce::jmin (left, (bar + 1) * 16.0 - s);
                bars.try_emplace (bar).first->second[(size_t) n.pitchClass] += here;
                s += here; left -= here;
            }
        }
        // compases "limpios": cada uno con pocas notas distintas (un acorde), no mitad de uno y mitad de otro
        double clean = 0, total = 0;
        for (const auto& [bar, c] : bars)
        {
            double sum = 0, squares = 0;
            for (double x : c) { sum += x; squares += x * x; }
            clean += squares / sum; total += sum;
        }
        const double score = onBeat / all + 4.0 * clean / total + (k == 0 ? 0.03 : k % 4 == 0 ? 0.015 : 0.0);
        if (score > top) { top = score; bestShift = k; }
    }
    g.start = origin + bestShift * step;
    return g;
}

MidiTranscriber::Result LayerSplitter::readMidiFile (const juce::File& f, double& bpm)
{
    MidiTranscriber::Result r;
    juce::MidiFile mf;
    juce::FileInputStream in (f);
    if (! in.openedOk() || ! mf.readFrom (in)) { r.error = "No pude abrir ese MIDI."; return r; }

    juce::MidiMessageSequence tempo;
    mf.findAllTempoEvents (tempo);
    bpm = tempo.getNumEvents() > 0 ? 60.0 / tempo.getEventPointer (0)->message.getTempoSecondsPerQuarterNote() : 0.0;
    mf.convertTimestampTicksToSeconds();

    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*mf.getTrack (t));
        seq.updateMatchedPairs();
        std::map<int, int> trackOfChannel;
        std::map<int, int> program;
        juce::String name;
        for (auto* ev : seq)
        {
            const auto& m = ev->message;
            if (m.isTrackNameEvent()) name = m.getTextFromTextMetaEvent();
            if (m.isProgramChange()) program[m.getChannel()] = m.getProgramChangeNumber();
            if (! m.isNoteOn()) continue;
            const int ch = m.getChannel();
            if (trackOfChannel.count (ch) == 0)
            {
                trackOfChannel[ch] = (int) r.tracks.size();
                // las capas que exporta este mismo plugin conservan su papel
                int pr = program.count (ch) ? program[ch] : 0;
                if (name.containsIgnoreCase ("bajo") || name.containsIgnoreCase ("bass")) pr = 38;
                else if (name.containsIgnoreCase ("melod")) pr = 80;
                r.tracks.push_back ({ name.isNotEmpty() ? name : "Canal " + juce::String (ch), pr, ch == 10 });
            }
            const double end = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() : m.getTimeStamp() + 0.25;
            if (end > m.getTimeStamp())
                r.notes.push_back ({ trackOfChannel[ch], m.getTimeStamp(), end, m.getNoteNumber(), (int) m.getVelocity() });
        }
    }
    r.ok = ! r.notes.empty();
    if (! r.ok) r.error = "Ese MIDI no tiene notas.";
    return r;
}
