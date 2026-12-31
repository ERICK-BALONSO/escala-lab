#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

#include "Sounds.h"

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
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "playWithHost", 1 }, "Sonar con el Play de FL", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "sound", 1 }, "Sonido", Sounds::names(), 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing", 0.0f, 1.0f, 0.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "humanize", 1 }, "Humanizar", 0.0f, 1.0f, 0.0f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "chords", 1 }, "Acordes", false));
    for (int i = 0; i < Pattern::numLayers; ++i)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { EscalaLabProcessor::layerParamId (i), 1 },
                                                     juce::String ("Escuchar ") + Pattern::layerName (i), true));
    return l;
}

EscalaLabProcessor::EscalaLabProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "EscalaLab", createLayout())
{
    for (int i = 0; i < 16; ++i) synth.addVoice (new Sounds::Voice (soundPreset, bassSound));
    synth.addSound (new Sounds::Sound (false));
    synth.addSound (new Sounds::Sound (true));
    for (auto id : { "swing", "humanize", "chords" }) params.addParameterListener (id, this);
    for (int i = 0; i < Pattern::numLayers; ++i) params.addParameterListener (layerParamId (i), this);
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
    generated.ensureSize (4096);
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
GeneratorSettings EscalaLabProcessor::getGeneratorSettings() const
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
    s.style = (int) params.getRawParameterValue ("style")->load();
    s.withChords = params.getRawParameterValue ("chords")->load() > 0.5f;
    return s;
}

// ---- Historial ----
void EscalaLabProcessor::saveCurrentBatch()
{
    if (historyPos < 0) return;
    auto& b = history[(size_t) historyPos];
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        b.patterns = variations;   // con lo que hayas editado a mano
    }
    b.ratings = ratings;
    b.selected = selected.load();
}

void EscalaLabProcessor::showBatch (const Batch& b)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        variations = b.patterns;
    }
    ratings = b.ratings;
    selected = b.selected;
    resetPreview = true;
    if (! previewing.load()) playheadSteps = -1.0;
    refreshPlayback();
    ++patternVersion;
}

void EscalaLabProcessor::addBatch (Batch b)
{
    saveCurrentBatch();
    history.resize ((size_t) (historyPos + 1));
    history.push_back (std::move (b));
    if ((int) history.size() > maxHistory) history.erase (history.begin());
    historyPos = (int) history.size() - 1;
    showBatch (history.back());
}

void EscalaLabProcessor::openBatch (int index)
{
    saveCurrentBatch();
    historyPos = index;
    showBatch (history[(size_t) index]);
}

void EscalaLabProcessor::remixSelected (MelodyGenerator::Remix what)
{
    const auto source = getPattern();
    if (source.notes.empty()) return;
    const auto s = getGeneratorSettings();
    Batch b;
    b.patterns[0] = source;
    std::vector<const std::vector<MelodyNote>*> avoid { &source.notes };
    for (int i = 1; i < numVariations; ++i)
    {
        auto& p = b.patterns[(size_t) i];
        p = MelodyGenerator::remix (source, s, what, (float) i / (float) (numVariations - 1), nextSeed + i, avoid);
        avoid.push_back (&p.notes);
    }
    nextSeed += 104729;
    b.selected = 1;
    addBatch (std::move (b));
}

void EscalaLabProcessor::generateVariations()
{
    const auto s = getGeneratorSettings();
    const int style = s.style;
    juce::Random lr (nextSeed);
    std::vector<int> allowedStyles;
    for (int st = 0; st < Styles::numStyles; ++st)
        if (std::find (dislikedStyles.begin(), dislikedStyles.end(), st) == dislikedStyles.end()) allowedStyles.push_back (st);
    if (allowedStyles.empty()) for (int st = 0; st < Styles::numStyles; ++st) allowedStyles.push_back (st);

    // que no se parezcan entre ellas ni a las de las últimas tandas
    std::vector<const std::vector<MelodyNote>*> avoid;
    for (size_t h = history.size() > 8 ? history.size() - 8 : 0; h < history.size(); ++h)
        for (auto& p : history[h].patterns) avoid.push_back (&p.notes);

    Batch b;
    for (int i = 0; i < numVariations; ++i)
    {
        // "Sorpresa": cada variación con un estilo distinto (sin los que no te gustaron)
        auto si = s;
        si.style = style >= Styles::sorpresa ? allowedStyles[(size_t) ((i + (int) (nextSeed % 97)) % (int) allowedStyles.size())] : style;
        // Me gusta: la mayoría de las variaciones se parecen a las que te gustaron
        if (! likedStyles.empty() && i < 5)
        {
            if (style >= Styles::sorpresa) si.style = likedStyles[(size_t) lr.nextInt ((int) likedStyles.size())];
            if (! si.useRhythm && ! likedRhythms.empty() && lr.nextFloat() < 0.6f)
            {
                si.useRhythm = true;
                si.rhythm = likedRhythms[(size_t) lr.nextInt ((int) likedRhythms.size())];
                si.rhythmFreedom = 0.25f;
            }
        }
        b.patterns[(size_t) i] = MelodyGenerator::generate (si, nextSeed + i, avoid);
        avoid.push_back (&b.patterns[(size_t) i].notes);
    }
    nextSeed += 104729;
    addBatch (std::move (b));
}

void EscalaLabProcessor::refreshPlayback()
{
    auto p = MelodyGenerator::applyFeel (audition != nullptr ? *audition : getPattern(), params.getRawParameterValue ("swing")->load(),
                                         params.getRawParameterValue ("humanize")->load());
    for (int i = 0; i < Pattern::numLayers; ++i)
        if (audition == nullptr && ! isLayerOn (i)) p.layer (i).clear();
    playPatternStyle = p.styleId;
    const juce::SpinLock::ScopedLockType sl (lock);
    playPattern = std::move (p);
    ++playVersion;
}

bool EscalaLabProcessor::isLayerOn (int layer) const
{
    if (auto* v = params.getRawParameterValue (layerParamId (layer))) return v->load() > 0.5f;
    return true;
}

void EscalaLabProcessor::setLayerOn (int layer, bool on)
{
    if (auto* prm = params.getParameter (layerParamId (layer)))
        prm->setValueNotifyingHost (on ? 1.0f : 0.0f);
    refreshPlayback();
}

Pattern EscalaLabProcessor::getPlaybackPattern() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return playPattern;
}

void EscalaLabProcessor::rateVariation (int i, int rating)
{
    i = juce::jlimit (0, numVariations - 1, i);
    ratings[(size_t) i] = rating;
    Pattern p;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        p = variations[(size_t) i];
    }
    if (rating > 0)
    {
        likedStyles.push_back (p.styleId);
        std::array<bool, 16> rh {};
        for (auto& n : p.notes) if (n.start < 16) rh[(size_t) juce::jlimit (0, 15, (int) n.start)] = true;
        likedRhythms.push_back (rh);
        if (likedStyles.size() > 12) { likedStyles.erase (likedStyles.begin()); likedRhythms.erase (likedRhythms.begin()); }
        dislikedStyles.erase (std::remove (dislikedStyles.begin(), dislikedStyles.end(), p.styleId), dislikedStyles.end());
    }
    else if (rating < 0)
    {
        // si ya no te gustó 2 veces un estilo, se deja de usar en "Sorpresa"
        const int count = (int) std::count (dislikedStyles.begin(), dislikedStyles.end(), p.styleId);
        dislikedStyles.push_back (p.styleId);
        juce::ignoreUnused (count);
    }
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
    refreshPlayback();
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
    refreshPlayback();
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
    if (shouldPlay && ! previewing.load()) resetPreview = true;   // después de una pausa, Play vuelve a empezar
    previewing = shouldPlay;
}

void EscalaLabProcessor::stopPreview()
{
    previewing = false;
    cue = -1.0;
    resetPreview = true;
    playheadSteps = -1.0;
}

void EscalaLabProcessor::setAudition (const Pattern* p)
{
    if (p == nullptr && audition == nullptr) return;
    audition = p != nullptr ? std::make_unique<Pattern> (*p) : nullptr;
    auditioning = audition != nullptr;
    refreshPlayback();
}

juce::File EscalaLabProcessor::exportMidiToTempFile (int what, bool singleTrack)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoy-Lab");
    dir.createDirectory();

    juce::String name = "MonoBoy_" + Scales::shortNoteName (getRoot() + 12).dropLastCharacters (1) + "_"
                        + juce::String (Scales::all()[(size_t) getScale1()].name).removeCharacters (" ()")
                        + "_v" + juce::String (getSelectedVariation() + 1)
                        + (what == 1 ? "_melodia" : what == 2 ? "_acordes" : what == 3 ? "_bajo" : what == 4 ? "_arpegio" : "") + ".mid";
    auto file = dir.getChildFile (name);
    if (file.existsAsFile() && ! file.deleteFile()) file = file.getNonexistentSibling();   // FL todavía lo tiene abierto
    if (singleTrack)
    {
        const auto midi = MelodyGenerator::midiForClipboard (getPlaybackPattern(), getEffectiveBpm(), what);
        return ! midi.isEmpty() && file.replaceWithData (midi.getData(), midi.getSize()) ? file : juce::File();
    }
    if (MelodyGenerator::writeMidiFile (getPlaybackPattern(), getEffectiveBpm(), file, what))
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
    for (int ch = 0; ch < Pattern::numLayers; ++ch)
        for (int n = 0; n < 128; ++n)
            if (activeNotes[(size_t) ch][(size_t) n])
            {
                out.addEvent (juce::MidiMessage::noteOff (ch + 1, n), sample);
                activeNotes[(size_t) ch][(size_t) n] = false;
            }
}

bool EscalaLabProcessor::getLoop (int lengthSteps, double& start, double& end) const
{
    const double L = juce::jmax (1, lengthSteps), a = loopStart.load(), b = juce::jmin (L, loopEnd.load());
    const bool part = a >= 0.0 && b - a >= 0.5 && (a > 0.0 || b < L);
    start = part ? a : 0.0;
    end = part ? b : L;
    return part;
}

double EscalaLabProcessor::getStartStep (int lengthSteps) const
{
    double a, b;
    getLoop (lengthSteps, a, b);
    const double c = cue.load();
    return c >= a && c < b ? c : a;
}

// Si editas mientras suena, una nota puede cambiar de lugar antes de apagarse: aquí se apaga para que no se quede pegada.
void EscalaLabProcessor::stopOrphanNotes (const Pattern& p, double pos, juce::MidiBuffer& out)
{
    for (int ch = 0; ch < Pattern::numLayers; ++ch)
        for (int pitch = 0; pitch < 128; ++pitch)
        {
            auto& on = activeNotes[(size_t) ch][(size_t) pitch];
            if (! on) continue;
            bool found = false;
            for (const auto& n : p.layer (ch))
                if (n.pitch == pitch && n.start <= pos && n.start + n.length > pos) { found = true; break; }
            if (! found) { out.addEvent (juce::MidiMessage::noteOff (ch + 1, pitch), 0); on = false; }
        }
}

void EscalaLabProcessor::renderRange (double from, double to, int startSample, double samplesPerStep,
                                      const Pattern& p, juce::MidiBuffer& out, double loopFrom, double loopTo)
{
    double a = from;
    const double span = to - from;
    double done = 0.0;

    while (done < span)
    {
        const bool wraps = loopTo - a <= span - done;   // en este tramo se llega al final y se regresa al inicio
        const double b = wraps ? loopTo : a + (span - done);
        const double chunk = b - a;
        const int base = startSample + (int) (done * samplesPerStep);

        auto toSample = [&] (double pos) { return base + (int) ((pos - a) * samplesPerStep); };

        // canal 1 = melodía, 2 = acordes, 3 = bajo, 4 = arpegio
        for (int ch = 0; ch < Pattern::numLayers; ++ch)
        {
            const auto& list = p.layer (ch);
            auto& active = activeNotes[(size_t) ch];
            for (const auto& n : list)
            {
                const double end = juce::jmin (n.start + n.length, loopTo);
                if (end > a && end <= b && active[(size_t) n.pitch])
                {
                    out.addEvent (juce::MidiMessage::noteOff (ch + 1, n.pitch), juce::jmax (startSample, toSample (end) - 1));
                    active[(size_t) n.pitch] = false;
                }
            }
            for (const auto& n : list)
            {
                if (n.start >= a && n.start < b)
                {
                    const int s = toSample (n.start);
                    if (active[(size_t) n.pitch])
                        out.addEvent (juce::MidiMessage::noteOff (ch + 1, n.pitch), s);
                    out.addEvent (juce::MidiMessage::noteOn (ch + 1, n.pitch, (juce::uint8) ((ch == 0 || ch == 2) ? n.velocity : n.velocity * 3 / 4)), s);
                    active[(size_t) n.pitch] = true;
                }
            }
        }

        done += chunk;
        if (! wraps) break;
        a = loopFrom;
    }
}

void EscalaLabProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    soundPreset = (int) params.getRawParameterValue ("sound")->load();
    {
        // la capa de bajo suena con un bajo: el elegido si ya es bajo, si no un 808 o bajo synth según el estilo
        const int st = playPatternStyle.load();
        bassSound = Sounds::isBass (soundPreset.load()) ? soundPreset.load()
                  : ((st == Styles::Trap || st == Styles::HipHop || st == Styles::Libre) ? (int) Sounds::Bajo808 : (int) Sounds::BajoSynth);
    }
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

    // Solo toca junto con FL si "Sonar con FL" está encendido; si no, solo con Enter / Play del plugin.
    const bool withHost = params.getRawParameterValue ("playWithHost")->load() > 0.5f;
    const bool hostDrives = hostPlaying && withHost;
    const double bpmNow = hostDrives ? hostBpm.load() : getEffectiveBpm();
    const double samplesPerStep = getSampleRate() * 60.0 / juce::jmax (20.0, bpmNow) / 4.0;
    const double stepsThisBlock = numSamples / samplesPerStep;

    // Copia el patrón solo cuando cambia (así el audio no pide memoria en cada bloque).
    generated.clear();
    bool patternChanged = false;
    bool gotPattern = audioPatternVersion == playVersion.load();
    if (! gotPattern)
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked())
        {
            audioPattern = playPattern;
            audioPatternVersion = playVersion.load();
            patternChanged = true;
            gotPattern = true;
        }
    }
    const Pattern& p = audioPattern;

    const bool playing = hostDrives || previewing.load();
    if (! playing && wasPlaying)
    {
        allNotesOff (generated, 0);
        playheadSteps = -1.0;   // la línea regresa a donde empieza Play
    }

    if (playing && gotPattern)
    {
        const double L = (double) juce::jmax (1, p.lengthSteps);
        double from, loopFrom = 0.0, loopTo = L;
        if (hostDrives)
        {
            // con el Play de FL suena toda, para que siga alineada con tu proyecto
            from = std::fmod (ppq * 4.0, L);
            if (from < 0.0) from += L;
        }
        else
        {
            if (! auditioning.load()) getLoop (p.lengthSteps, loopFrom, loopTo);
            const bool restart = resetPreview.exchange (false);
            from = ! restart ? previewPosSteps : auditioning.load() ? 0.0 : getStartStep (p.lengthSteps);
            if (restart) allNotesOff (generated, 0);
            if (from < loopFrom || from >= loopTo) { allNotesOff (generated, 0); from = loopFrom; }
            const double inside = std::fmod (from - loopFrom + stepsThisBlock, loopTo - loopFrom);
            previewPosSteps = loopFrom + inside;
        }
        if (patternChanged) stopOrphanNotes (p, from, generated);
        renderRange (from, from + stepsThisBlock, 0, samplesPerStep, p, generated, loopFrom, loopTo);
        playheadSteps = from;
    }
    wasPlaying = playing;

    // Lo que tocas con tu teclado (o haciendo clic en el piano) también suena y sale.
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);
    generated.addEvents (midi, 0, numSamples, 0);
    synth.renderNextBlock (buffer, generated, 0, numSamples);
    const float vol = params.getRawParameterValue ("volume")->load();
    if (vol <= 0.001f) buffer.clear();   // volumen en cero = silencio total
    else buffer.applyGain (vol);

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
    extra->setAttribute ("loopStart", loopStart.load());
    extra->setAttribute ("loopEnd", loopEnd.load());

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
        pe->setAttribute ("cn", variations[(size_t) v].chordNames);
        pe->setAttribute ("st", variations[(size_t) v].styleId);
        static const char* tags[] = { "N", "C", "B", "A" };
        for (int l = 1; l < Pattern::numLayers; ++l)
            for (auto& n : variations[(size_t) v].layer (l))
            {
                auto* ce = pe->createNewChildElement (tags[l]);
                ce->setAttribute ("p", n.pitch); ce->setAttribute ("s", n.start);
                ce->setAttribute ("l", n.length); ce->setAttribute ("v", n.velocity);
            }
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
            pat.chordNames = pe->getStringAttribute ("cn");
            pat.styleId = pe->getIntAttribute ("st");
            static const char* tags[] = { "N", "C", "B", "A" };
            for (int l = 1; l < Pattern::numLayers; ++l)
                for (auto* ce : pe->getChildWithTagNameIterator (tags[l]))
                    pat.layer (l).push_back ({ ce->getIntAttribute ("p"), ce->getDoubleAttribute ("s"),
                                               ce->getDoubleAttribute ("l"), ce->getIntAttribute ("v", 90) });
            for (auto* ne : pe->getChildWithTagNameIterator ("N"))
                pat.notes.push_back ({ ne->getIntAttribute ("p"), ne->getDoubleAttribute ("s"),
                                       ne->getDoubleAttribute ("l"), ne->getIntAttribute ("v", 100) });
        }
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            rhythm = rh;
            if (v > 0) variations = loaded;
        }
        history.assign (1, {});   // el historial empieza en lo que se acaba de abrir
        historyPos = 0;
        ratings.fill (0);
        setLoop (extra->getDoubleAttribute ("loopStart"), extra->getDoubleAttribute ("loopEnd"));
        selected = juce::jlimit (0, numVariations - 1, extra->getIntAttribute ("selected"));
        xml->removeChildElement (extra, true);
    }

    if (xml->hasTagName (params.state.getType()))
        params.replaceState (juce::ValueTree::fromXml (*xml));
    refreshPlayback();
    ++patternVersion;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EscalaLabProcessor(); }

juce::AudioProcessorEditor* EscalaLabProcessor::createEditor() { return new EscalaLabEditor (*this); }

// ---------- Presets ----------
namespace
{
    struct FactoryPreset
    {
        const char* name;
        int root, scale1, scale2, style, sound, bpm, bars, octave;
        float density, jumps, swing, humanize;
        bool chords;
        const char* rhythm;
    };

    // scale2: -1 = ninguna. escalas: 0 Mayor, 1 Menor nat, 2 Menor arm, 4 Penta may, 5 Penta men, 7 Dorica, 8 Frigia, 12 Frigia dom
    // estilos: ver Styles::Id;  sonidos: ver Sounds::Id
    const FactoryPreset factoryPresets[] = {
        { "Reggaeton oscuro (La frigia)",   9, 8, -1, Styles::Reggaeton, Sounds::LeadReggaeton, 94, 2, 4, 0.55f, 0.25f, 0.0f, 0.25f, true, "x..x..x.x..x..x." },
        { "Reggaeton romantico (Sol men)",   7, 1, -1, Styles::Reggaeton, Sounds::PianoElectrico, 90, 2, 4, 0.5f, 0.3f, 0.0f, 0.3f, true, "x..x..x...x..x.." },
        { "Trap triste (Do# men arm)",       1, 2, -1, Styles::Trap, Sounds::Campanas, 140, 2, 4, 0.6f, 0.35f, 0.0f, 0.2f, true, "x..x..x...x.x..." },
        { "Drill oscuro (Fa# men arm)",      6, 2, -1, Styles::Trap, Sounds::Flauta, 142, 2, 4, 0.55f, 0.5f, 0.0f, 0.2f, false, "x..x.x..x..x.x.x" },
        { "Afrobeat feliz (Sol mayor)",      7, 0, 4, Styles::Afrobeat, Sounds::GuitarraAfro, 105, 2, 4, 0.5f, 0.3f, 0.45f, 0.35f, true, "x..x..x...x..x.." },
        { "Afro emotivo (Re dorica)",        2, 7, -1, Styles::Afrobeat, Sounds::Marimba, 102, 2, 4, 0.5f, 0.3f, 0.4f, 0.35f, true, "x.x..x.x..x.x..." },
        { "Dancehall (Re menor)",            2, 1, 5, Styles::Dancehall, Sounds::Organo, 100, 2, 4, 0.55f, 0.3f, 0.2f, 0.3f, true, "x..x..x...x.x..." },
        { "Corrido tumbado (Mi frigia dom)", 4, 12, -1, Styles::Regional, Sounds::GuitarraAfro, 120, 2, 4, 0.65f, 0.4f, 0.0f, 0.3f, false, "x.xx.xx.x.xx.xx." },
        { "R&B lo-fi (Fa dorica)",           5, 7, -1, Styles::RnB, Sounds::PianoElectrico, 85, 2, 4, 0.4f, 0.35f, 0.5f, 0.4f, true, "x.....x...x....." },
        { "Dembow dominicano (La menor)",    9, 1, -1, Styles::Dembow, Sounds::Metales, 125, 2, 4, 0.65f, 0.3f, 0.0f, 0.2f, true, "x..x..x.x..x..x." },
        { "Dembow perreo (Re menor)",        2, 1, 5, Styles::Dembow, Sounds::SynthFunk, 122, 2, 4, 0.6f, 0.25f, 0.0f, 0.25f, true, "x.x.x..x.x.x..x." },
        { "Hip Hop boom bap (Re menor)",     2, 1, -1, Styles::HipHop, Sounds::PianoBoomBap, 90, 2, 4, 0.45f, 0.35f, 0.55f, 0.35f, true, "x.....x.x......." },
        { "Rap oscuro (Mi menor arm)",       4, 2, -1, Styles::HipHop, Sounds::Metales, 86, 2, 4, 0.4f, 0.4f, 0.5f, 0.3f, true, "x...x..x..x....." },
        { "Trap melodico (Si menor)",        11, 1, 5, Styles::Trap, Sounds::PianoElectrico, 145, 2, 4, 0.55f, 0.35f, 0.0f, 0.2f, true, "x..x..x...x.x..." },
        { "Funk brasileno (Fa# menor)",      6, 1, -1, Styles::FunkBR, Sounds::SynthFunk, 130, 2, 4, 0.6f, 0.3f, 0.0f, 0.2f, true, "x..x..x...x..x.." },
        { "Funk mandelao (Do# frigia)",      1, 8, -1, Styles::FunkBR, Sounds::Flauta, 130, 2, 4, 0.55f, 0.4f, 0.0f, 0.2f, true, "xx.x..x.xx.x..x." },
        { "Caribeno soca (Do mayor)",        0, 0, 4, Styles::Caribe, Sounds::SteelPan, 120, 2, 5, 0.65f, 0.3f, 0.2f, 0.3f, true, "x.xx.x.xx.x.x.x." },
        { "Calypso alegre (Fa mayor)",       5, 0, -1, Styles::Caribe, Sounds::SteelPan, 105, 2, 5, 0.55f, 0.3f, 0.35f, 0.35f, true, "x..x.x.x..x.x.x." },
    };
}

juce::File EscalaLabProcessor::getPresetFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("MonoBoy-Lab").getChildFile ("Presets");
}

juce::StringArray EscalaLabProcessor::getPresetNames() const
{
    juce::StringArray names;
    for (auto& f : factoryPresets) names.add (f.name);
    for (auto& f : getPresetFolder().findChildFiles (juce::File::findFiles, false, "*.mbpreset"))
        names.addIfNotAlreadyThere ("* " + f.getFileNameWithoutExtension());
    return names;
}

void EscalaLabProcessor::loadPreset (const juce::String& name)
{
    for (auto& f : factoryPresets)
        if (name == f.name)
        {
            setParamValue ("root", (float) f.root);
            setParamValue ("scale1", (float) f.scale1);
            setParamValue ("scale2", (float) (f.scale2 + 1)); // 0 = Ninguna
            setParamValue ("style", (float) f.style);
            setParamValue ("sound", (float) f.sound);
            setParamValue ("followHost", 0.0f);
            setParamValue ("bpm", (float) f.bpm);
            setParamValue ("bars", (float) (f.bars == 1 ? 0 : f.bars == 2 ? 1 : f.bars == 4 ? 2 : 3));
            setParamValue ("octave", (float) f.octave);
            setParamValue ("density", f.density);
            setParamValue ("jumps", f.jumps);
            setParamValue ("swing", f.swing);
            setParamValue ("humanize", f.humanize);
            setParamValue ("chords", f.chords ? 1.0f : 0.0f);
            std::array<bool, 16> rh {};
            for (int i = 0; i < 16; ++i) rh[(size_t) i] = f.rhythm[i] == 'x';
            setRhythm (rh);
            currentPreset = name;
            generateVariations();
            return;
        }

    const auto file = getPresetFolder().getChildFile (name.fromFirstOccurrenceOf ("* ", false, false) + ".mbpreset");
    if (auto xml = juce::XmlDocument::parse (file))
    {
        for (auto* pe : xml->getChildWithTagNameIterator ("P"))
            setParamValue (pe->getStringAttribute ("id"), (float) pe->getDoubleAttribute ("v"));
        const auto r = xml->getStringAttribute ("rhythm");
        std::array<bool, 16> rh {};
        for (int i = 0; i < 16 && i < r.length(); ++i) rh[(size_t) i] = r[i] == '1';
        setRhythm (rh);
        currentPreset = name;
        generateVariations();
    }
}

void EscalaLabProcessor::savePreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty()) return;
    juce::XmlElement xml ("MonoBoyPreset");
    for (auto id : { "root", "scale1", "scale2", "style", "sound", "bpm", "followHost", "bars", "octave",
                     "density", "jumps", "swing", "humanize", "chords", "useRhythm" })
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (params.getParameter (id)))
        {
            auto* pe = xml.createNewChildElement ("P");
            pe->setAttribute ("id", id);
            pe->setAttribute ("v", p->convertFrom0to1 (p->getValue()));
        }
    juce::String r;
    for (bool b : getRhythm()) r << (b ? "1" : "0");
    xml.setAttribute ("rhythm", r);
    getPresetFolder().createDirectory();
    xml.writeTo (getPresetFolder().getChildFile (name + ".mbpreset"));
    currentPreset = "* " + name;
}
