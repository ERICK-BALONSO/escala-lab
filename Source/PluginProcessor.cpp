#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

// ---------- Sonido sencillo para escuchar la melodía ----------
namespace
{
    struct SimpleSound : juce::SynthesiserSound
    {
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    struct SimpleVoice : juce::SynthesiserVoice
    {
        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SimpleSound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
        {
            phase = 0.0;
            freq = juce::MidiMessage::getMidiNoteInHertz (note);
            level = velocity * 0.22f;
            adsr.setSampleRate (getSampleRate());
            adsr.setParameters ({ 0.005f, 0.25f, 0.55f, 0.18f });
            adsr.noteOn();
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff) adsr.noteOff();
            else { adsr.reset(); clearCurrentNote(); }
        }

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive()) return;
            const double inc = freq / getSampleRate();
            for (int i = 0; i < num; ++i)
            {
                // seno + un poco de triángulo = sonido tipo "pluck" suave
                const double tri = 2.0 * std::abs (2.0 * (phase - std::floor (phase + 0.5))) - 1.0;
                const float s = (float) (0.75 * std::sin (juce::MathConstants<double>::twoPi * phase) + 0.25 * tri)
                                * level * adsr.getNextSample();
                for (int ch = 0; ch < out.getNumChannels(); ++ch)
                    out.addSample (ch, start + i, s);
                phase += inc;
                if (phase >= 1.0) phase -= 1.0;
            }
            if (! adsr.isActive()) clearCurrentNote();
        }

        double phase = 0.0, freq = 440.0;
        float level = 0.0f;
        juce::ADSR adsr;
    };
}

// ---------- Parámetros ----------
juce::AudioProcessorValueTreeState::ParameterLayout EscalaLabProcessor::createLayout()
{
    juce::StringArray notes, scales, scales2 { "Ninguna" };
    for (int i = 0; i < 12; ++i) notes.add (Scales::noteName (i));
    for (auto& s : Scales::all()) { scales.add (s.name); scales2.add (s.name); }

    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "root", 1 }, "Tonica", notes, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale1", 1 }, "Escala 1", scales, 1));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale2", 1 }, "Escala 2", scales2, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "octave", 1 }, "Octava", 2, 6, 4));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bars", 1 }, "Compases", StringArray { "1", "2", "4", "8" }, 2));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "density", 1 }, "Densidad", 0.0f, 1.0f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "jumps", 1 }, "Saltos", 0.0f, 1.0f, 0.3f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "useRhythm", 1 }, "Usar mi ritmo", false));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volumen", 0.0f, 1.0f, 0.7f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Estilo", Styles::names(), Styles::sorpresa));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "bpm", 1 }, "BPM", 40, 220, 120));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "followHost", 1 }, "Seguir tempo de FL", true));
    return l;
}

EscalaLabProcessor::EscalaLabProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "EscalaLab", createLayout())
{
    for (int i = 0; i < 8; ++i) synth.addVoice (new SimpleVoice());
    synth.addSound (new SimpleSound());
    generateVariations();
}

bool EscalaLabProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void EscalaLabProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
}

// ---------- Escalas ----------
int EscalaLabProcessor::getRoot() const   { return (int) params.getRawParameterValue ("root")->load(); }
int EscalaLabProcessor::getScale1() const { return (int) params.getRawParameterValue ("scale1")->load(); }
int EscalaLabProcessor::getScale2() const { return (int) params.getRawParameterValue ("scale2")->load() - 1; }
std::array<bool, 12> EscalaLabProcessor::getScaleMask1() const { return Scales::mask (getRoot(), getScale1()); }
std::array<bool, 12> EscalaLabProcessor::getScaleMask2() const { return Scales::mask (getRoot(), getScale2()); }

std::array<bool, 12> EscalaLabProcessor::getCombinedMask() const
{
    auto a = getScaleMask1();
    const auto b = getScaleMask2();
    for (size_t i = 0; i < 12; ++i) a[i] = a[i] || b[i];
    return a;
}

// ---------- Melodías ----------
void EscalaLabProcessor::generateVariations()
{
    GeneratorSettings s;
    s.root = getRoot();
    s.allowed = getCombinedMask();
    s.baseOctave = (int) params.getRawParameterValue ("octave")->load();
    static const int barOptions[] = { 1, 2, 4, 8 };
    s.bars = barOptions[juce::jlimit (0, 3, (int) params.getRawParameterValue ("bars")->load())];
    s.density = params.getRawParameterValue ("density")->load();
    s.jumps = params.getRawParameterValue ("jumps")->load();
    s.useRhythm = params.getRawParameterValue ("useRhythm")->load() > 0.5f;
    s.rhythm = getRhythm();
    const int style = (int) params.getRawParameterValue ("style")->load();

    std::array<Pattern, numVariations> fresh;
    for (int i = 0; i < numVariations; ++i)
    {
        // "Sorpresa": cada variación con un estilo distinto
        s.style = style >= Styles::sorpresa ? (i + (int) (nextSeed % Styles::numStyles)) % Styles::numStyles : style;
        fresh[(size_t) i] = MelodyGenerator::generate (s, nextSeed + i * 7919);
    }
    nextSeed += 104729;

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        variations = fresh;
    }
    selected = 0;
    resetPreview = true;
    ++patternVersion;
}

double EscalaLabProcessor::getEffectiveBpm() const
{
    const bool follow = params.getRawParameterValue ("followHost")->load() > 0.5f;
    return (follow && hostHasBpm.load()) ? hostBpm.load() : (double) params.getRawParameterValue ("bpm")->load();
}

void EscalaLabProcessor::selectVariation (int i)
{
    selected = juce::jlimit (0, numVariations - 1, i);
    ++patternVersion;
}

Pattern EscalaLabProcessor::getPattern() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return variations[(size_t) selected.load()];
}

void EscalaLabProcessor::setPattern (const Pattern& p)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        variations[(size_t) selected.load()] = p;
    }
    ++patternVersion;
}

void EscalaLabProcessor::clearPattern()
{
    auto p = getPattern();
    p.notes.clear();
    setPattern (p);
}

std::array<bool, 16> EscalaLabProcessor::getRhythm() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return rhythm;
}

void EscalaLabProcessor::setRhythm (const std::array<bool, 16>& r)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    rhythm = r;
}

void EscalaLabProcessor::setPreviewing (bool shouldPlay)
{
    previewing = shouldPlay;
}

juce::File EscalaLabProcessor::exportMidiToTempFile()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("EscalaLab");
    dir.createDirectory();

    juce::String name = "EscalaLab_" + Scales::shortNoteName (getRoot() + 12).dropLastCharacters (1) + "_"
                        + juce::String (Scales::all()[(size_t) getScale1()].name).removeCharacters (" ()")
                        + "_v" + juce::String (getSelectedVariation() + 1) + ".mid";
    const auto file = dir.getChildFile (name);
    if (MelodyGenerator::writeMidiFile (getPattern(), getEffectiveBpm(), file))
        return file;
    return {};
}

// ---------- Lector de canciones ----------
void EscalaLabProcessor::setParamValue (const juce::String& id, float realValue)
{
    if (auto* p = params.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (realValue));
}

void EscalaLabProcessor::applySongKey (const SongAnalysis& a)
{
    setParamValue ("root", (float) a.root);
    setParamValue ("scale1", a.minor ? 1.0f : 0.0f);   // Menor natural / Mayor
    setParamValue ("scale2", 0.0f);                    // Ninguna
}

void EscalaLabProcessor::applySongBpm (const SongAnalysis& a)
{
    setParamValue ("followHost", 0.0f);
    setParamValue ("bpm", (float) std::round (a.bpm));
}

void EscalaLabProcessor::applySongRhythm (const SongAnalysis& a)
{
    setRhythm (a.rhythm);
    setParamValue ("useRhythm", 1.0f);
    ++patternVersion; // para que la interfaz repinte el pad
}

// ---------- Reproducción ----------
void EscalaLabProcessor::allNotesOff (juce::MidiBuffer& out, int sample)
{
    for (int n = 0; n < 128; ++n)
        if (activeNotes[(size_t) n])
        {
            out.addEvent (juce::MidiMessage::noteOff (1, n), sample);
            activeNotes[(size_t) n] = false;
        }
}

void EscalaLabProcessor::renderRange (double from, double to, int startSample, double samplesPerStep,
                                      const Pattern& p, juce::MidiBuffer& out)
{
    const double L = (double) juce::jmax (1, p.lengthSteps);
    double a = std::fmod (from, L);
    if (a < 0) a += L;
    const double span = to - from;
    double done = 0.0;

    while (done < span)
    {
        const double chunk = juce::jmin (span - done, L - a);
        const double b = a + chunk;
        const int base = startSample + (int) (done * samplesPerStep);

        auto toSample = [&] (double pos) { return base + (int) ((pos - a) * samplesPerStep); };

        for (const auto& n : p.notes)
        {
            const double end = juce::jmin (n.start + n.length, L);
            if (end > a && end <= b && activeNotes[(size_t) n.pitch])
            {
                out.addEvent (juce::MidiMessage::noteOff (1, n.pitch), juce::jmax (startSample, toSample (end) - 1));
                activeNotes[(size_t) n.pitch] = false;
            }
        }
        for (const auto& n : p.notes)
        {
            if (n.start >= a && n.start < b)
            {
                const int s = toSample (n.start);
                if (activeNotes[(size_t) n.pitch])
                    out.addEvent (juce::MidiMessage::noteOff (1, n.pitch), s);
                out.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), s);
                activeNotes[(size_t) n.pitch] = true;
            }
        }

        done += chunk;
        a = 0.0;
    }
}

void EscalaLabProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int numSamples = buffer.getNumSamples();

    bool hostPlaying = false;
    double ppq = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) { hostBpm = *bpm; hostHasBpm = true; }
            hostPlaying = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) ppq = *q;
        }

    if (getSampleRate() <= 0.0 || numSamples <= 0)
        return;

    // Con FL en Play se usa el tempo de FL; en la vista previa, el BPM elegido.
    const double bpmNow = hostPlaying ? hostBpm.load() : getEffectiveBpm();
    const double samplesPerStep = getSampleRate() * 60.0 / juce::jmax (20.0, bpmNow) / 4.0;
    const double stepsThisBlock = numSamples / samplesPerStep;

    juce::MidiBuffer generated;
    Pattern p;
    bool gotPattern = false;
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked())
        {
            p = variations[(size_t) selected.load()];
            gotPattern = true;
        }
    }

    const bool playing = hostPlaying || previewing.load();
    if (! playing && wasPlaying)
    {
        allNotesOff (generated, 0);
        playheadSteps = -1.0;
    }

    if (playing && gotPattern)
    {
        double from;
        if (hostPlaying) from = ppq * 4.0;
        else
        {
            if (resetPreview.exchange (false)) previewPosSteps = 0.0;
            from = previewPosSteps;
            previewPosSteps += stepsThisBlock;
        }
        renderRange (from, from + stepsThisBlock, 0, samplesPerStep, p, generated);
        playheadSteps = std::fmod (from, (double) juce::jmax (1, p.lengthSteps));
    }
    wasPlaying = playing;

    // Lo que tocas con tu teclado (o haciendo clic en el piano) también suena y sale.
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);
    generated.addEvents (midi, 0, numSamples, 0);
    synth.renderNextBlock (buffer, generated, 0, numSamples);
    buffer.applyGain (params.getRawParameterValue ("volume")->load());

    midi.swapWith (generated);
}

// ---------- Guardar / cargar ----------
void EscalaLabProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = params.copyState();
    auto xml = state.createXml();

    auto* extra = xml->createNewChildElement ("EscalaLabData");
    juce::String r;
    for (bool b : getRhythm()) r << (b ? "1" : "0");
    extra->setAttribute ("rhythm", r);
    extra->setAttribute ("selected", selected.load());

    const juce::SpinLock::ScopedLockType sl (lock);
    for (int v = 0; v < numVariations; ++v)
    {
        auto* pe = extra->createNewChildElement ("Pattern");
        pe->setAttribute ("length", variations[(size_t) v].lengthSteps);
        for (auto& n : variations[(size_t) v].notes)
        {
            auto* ne = pe->createNewChildElement ("N");
            ne->setAttribute ("p", n.pitch);
            ne->setAttribute ("s", n.start);
            ne->setAttribute ("l", n.length);
            ne->setAttribute ("v", n.velocity);
        }
        pe->setAttribute ("d", variations[(size_t) v].description);
    }
    copyXmlToBinary (*xml, destData);
}

void EscalaLabProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;

    if (auto* extra = xml->getChildByName ("EscalaLabData"))
    {
        const auto r = extra->getStringAttribute ("rhythm");
        std::array<bool, 16> rh {};
        for (int i = 0; i < 16 && i < r.length(); ++i) rh[(size_t) i] = r[i] == '1';

        std::array<Pattern, numVariations> loaded;
        int v = 0;
        for (auto* pe : extra->getChildWithTagNameIterator ("Pattern"))
        {
            if (v >= numVariations) break;
            auto& pat = loaded[(size_t) v++];
            pat.lengthSteps = pe->getIntAttribute ("length", 64);
            pat.description = pe->getStringAttribute ("d");
            for (auto* ne : pe->getChildWithTagNameIterator ("N"))
                pat.notes.push_back ({ ne->getIntAttribute ("p"), ne->getDoubleAttribute ("s"),
                                       ne->getDoubleAttribute ("l"), ne->getIntAttribute ("v", 100) });
        }
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            rhythm = rh;
            if (v > 0) variations = loaded;
        }
        selected = juce::jlimit (0, numVariations - 1, extra->getIntAttribute ("selected"));
        xml->removeChildElement (extra, true);
    }

    if (xml->hasTagName (params.state.getType()))
        params.replaceState (juce::ValueTree::fromXml (*xml));
    ++patternVersion;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EscalaLabProcessor(); }

juce::AudioProcessorEditor* EscalaLabProcessor::createEditor() { return new EscalaLabEditor (*this); }
