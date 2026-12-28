#include "MidiTranscriber.h"
#include "AiSeparator.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace
{
   #if JUCE_WINDOWS
    const char* programName = "monoboy_midi.exe";
   #else
    const char* programName = "monoboy_midi";
   #endif
    const char* modelName = "dettato-f16.gguf";
    constexpr double maxSeconds = 15.0 * 60.0;   // más largo usa demasiada memoria

    // Borra los archivos temporales al salir, pase lo que pase.
    struct TempFiles
    {
        juce::File audio, out, progress;
        TempFiles()
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoy-Lab");
            dir.createDirectory();
            const auto id = juce::Uuid().toString();
            audio = dir.getChildFile (id + ".f32");
            out = dir.getChildFile (id + ".txt");
            progress = dir.getChildFile (id + ".txt.progreso");
        }
        ~TempFiles() { audio.deleteFile(); out.deleteFile(); progress.deleteFile(); out.getSiblingFile (out.getFileName() + ".parte").deleteFile(); }
    };

    bool writeMono (juce::AudioFormatReader& reader, juce::int64 from, juce::int64 count, double newRate, const juce::File& file, const std::function<bool()>& shouldStop)
    {
        const int channels = (int) juce::jlimit (1u, 2u, reader.numChannels), block = 65536;
        juce::AudioBuffer<float> mono (1, (int) count), b (channels, block);
        for (juce::int64 pos = 0; pos < count; pos += block)
        {
            if (shouldStop()) return false;
            const int n = (int) juce::jmin ((juce::int64) block, count - pos);
            if (! reader.read (&b, 0, n, from + pos, true, channels > 1)) return false;
            mono.copyFrom (0, (int) pos, b, 0, 0, n);
            if (channels > 1) mono.addFrom (0, (int) pos, b, 1, 0, n);
        }
        if (channels > 1) mono.applyGain (0.5f);
        mono = AiSeparator::resample (mono, reader.sampleRate, newRate);

        juce::FileOutputStream os (file);
        if (! os.openedOk() || ! os.write (mono.getReadPointer (0), (size_t) mono.getNumSamples() * sizeof (float))) return false;
        os.flush();
        return os.getStatus().wasOk();
    }
}

juce::File MidiTranscriber::findFolder()
{
    for (const auto& d : AiSeparator::candidateFolders())
        if (d.getChildFile (programName).existsAsFile() && d.getChildFile (modelName).existsAsFile())
            return d;
    return {};
}

bool MidiTranscriber::isAvailable() { return findFolder() != juce::File(); }

MidiTranscriber::Result MidiTranscriber::transcribe (const juce::File& song, std::function<void (float)> progress, std::function<bool()> shouldStop, Range range)
{
    Result res;
    if (! shouldStop) shouldStop = [] { return false; };
    const auto dir = findFolder();
    if (dir == juce::File()) { res.error = "Falta el paquete de IA con el lector de MIDI."; return res; }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (song));
    if (reader == nullptr || reader->sampleRate <= 0) { res.error = "No pude abrir la cancion."; return res; }
    const auto from = juce::jlimit ((juce::int64) 0, reader->lengthInSamples, (juce::int64) (range.start * reader->sampleRate));
    auto count = reader->lengthInSamples - from;
    if (range.length > 0.0) count = juce::jmin (count, (juce::int64) (range.length * reader->sampleRate));
    if (count <= 0) { res.error = "Esa parte de la cancion esta vacia."; return res; }
    if ((double) count / reader->sampleRate > maxSeconds)
    {
        res.error = "La cancion dura mas de 15 minutos. Recortala y prueba otra vez.";
        return res;
    }

    // El motor solo busca batería con audio de 40 kHz o más: con 32 kHz se la salta y tarda menos.
    const double rate = range.drums ? reader->sampleRate : juce::jmin (32000.0, reader->sampleRate);
    TempFiles tmp;
    const bool written = writeMono (*reader, from, count, rate, tmp.audio, shouldStop);
    if (shouldStop()) { res.error = "Cancelado"; return res; }
    if (! written) { res.error = "No pude preparar el audio (revisa el espacio en disco)."; return res; }

    juce::ChildProcess process;
    const juce::StringArray args { dir.getChildFile (programName).getFullPathName(), dir.getChildFile (modelName).getFullPathName(),
                                   tmp.audio.getFullPathName(), juce::String (rate), tmp.out.getFullPathName() };
    if (! process.start (args, 0)) { res.error = "No pude abrir el lector de MIDI."; return res; }

    while (process.isRunning())
    {
        if (shouldStop()) { process.kill(); process.waitForProcessToFinish (2000); res.error = "Cancelado"; return res; }
        if (progress) progress (juce::jlimit (0.0f, 1.0f, tmp.progress.loadFileAsString().getFloatValue()));
        juce::Thread::sleep (200);
    }
    if (! tmp.out.existsAsFile()) { res.error = "El lector de MIDI se cerro antes de terminar."; return res; }
    return parse (tmp.out.loadFileAsString());
}

MidiTranscriber::Result MidiTranscriber::parse (const juce::String& text)
{
    Result r;
    bool finished = false;
    for (const auto& line : juce::StringArray::fromLines (text))
    {
        const auto w = juce::StringArray::fromTokens (line, " ", "");
        if (w[0] == "T" && w.size() >= 4)
            r.tracks.push_back ({ w.joinIntoString (" ", 3), juce::jlimit (0, 127, w[1].getIntValue()), w[2] == "1" });
        else if (w[0] == "N" && w.size() == 6)
        {
            const Note n { w[1].getIntValue(), w[2].getDoubleValue(), w[3].getDoubleValue(), w[4].getIntValue(), w[5].getIntValue() };
            if (juce::isPositiveAndBelow (n.track, (int) r.tracks.size()) && juce::isPositiveAndBelow (n.pitch, 128) && n.start >= 0 && n.end > n.start)
                r.notes.push_back (n);
        }
        else if (w[0] == "OK") finished = true;
        else if (w[0] == "ERROR") { r.error = line.fromFirstOccurrenceOf (" ", false, false); return r; }
    }
    if (! finished) r.error = "El lector de MIDI no termino.";
    else if (r.notes.empty()) r.error = "No encontre notas en esta cancion.";
    r.ok = r.error.isEmpty();
    return r;
}

bool MidiTranscriber::writeMidiFile (const Result& r, double bpm, double firstBeatSeconds, const juce::File& file)
{
    constexpr int ppq = 960;
    bpm = juce::jlimit (20.0, 400.0, bpm);
    const double ticksPerSecond = ppq * bpm / 60.0, bar = 240.0 / bpm;
    // Lo que suena antes del primer tiempo 1 se queda en compases completos antes.
    const double shift = std::ceil (juce::jmax (0.0, firstBeatSeconds) / bar - 1e-6) * bar - firstBeatSeconds;

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    juce::MidiMessageSequence tempo;
    tempo.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0);
    tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    mf.addTrack (tempo);

    int nextChannel = 1;
    for (size_t t = 0; t < r.tracks.size(); ++t)
    {
        const auto& track = r.tracks[t];
        int channel = 10;   // la batería siempre va en el canal 10
        if (! track.isDrum)
        {
            channel = nextChannel;
            nextChannel = nextChannel % 16 + 1;
            if (nextChannel == 10) ++nextChannel;
        }
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, track.name), 0);
        if (! track.isDrum) seq.addEvent (juce::MidiMessage::programChange (channel, track.program), 0);
        bool any = false;
        for (const auto& n : r.notes)
        {
            if (n.track != (int) t) continue;
            any = true;
            const double on = std::round (juce::jmax (0.0, n.start + shift) * ticksPerSecond);
            const double off = std::round (juce::jmax (0.0, n.end + shift) * ticksPerSecond);
            seq.addEvent (juce::MidiMessage::noteOn (channel, n.pitch, (juce::uint8) juce::jlimit (1, 127, n.velocity)), on);
            seq.addEvent (juce::MidiMessage::noteOff (channel, n.pitch), juce::jmax (on + 1.0, off));
        }
        if (! any) continue;
        seq.sort();
        seq.updateMatchedPairs();
        mf.addTrack (seq);
    }

    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out, 1);
}
