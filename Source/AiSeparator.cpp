#include "AiSeparator.h"
#include <juce_dsp/juce_dsp.h>
#include <onnxruntime_c_api.h>
#include <cmath>
#include <mutex>

namespace
{
#if JUCE_WINDOWS
    const char* libName = "monoboy_ort.dll";
#elif JUCE_MAC
    const char* libName = "libonnxruntime.dylib";
#else
    const char* libName = "libonnxruntime.so";
#endif
    const char* modelName = "htdemucs.onnx";

    constexpr int segLen = 343980;          // 7.8 s, lo que espera el modelo
    constexpr int nfft = 4096, hop = 1024;
    constexpr int frames = 336;             // ceil (segLen / hop)
    constexpr int fbins = 2048;             // nfft/2 (sin la de Nyquist)

    bool folderLooksOk (const juce::File& d)
    {
        return d.getChildFile (modelName).existsAsFile() && d.getChildFile (libName).existsAsFile();
    }

    // ---- ONNX Runtime cargado a mano (así no hace falta que la DLL esté junto a FL) ----
    struct Ort
    {
        juce::DynamicLibrary lib;
        const OrtApi* api = nullptr;
        OrtEnv* env = nullptr;
        OrtSession* session = nullptr;
        juce::String error;

        bool check (OrtStatus* st)
        {
            if (st == nullptr) return true;
            error = juce::String ("IA: ") + api->GetErrorMessage (st);
            api->ReleaseStatus (st);
            return false;
        }

        bool load (const juce::File& dir)
        {
            if (session != nullptr) return true;
            if (api == nullptr)
            {
                if (! lib.open (dir.getChildFile (libName).getFullPathName()))
                {
                    error = "No pude cargar el motor de IA (" + juce::String (libName) + ").";
                    return false;
                }
                using GetBase = const OrtApiBase* (ORT_API_CALL*) ();
                auto getBase = (GetBase) lib.getFunction ("OrtGetApiBase");
                if (getBase == nullptr) { error = "El motor de IA no es valido."; return false; }
                api = getBase()->GetApi (ORT_API_VERSION);
                if (api == nullptr) { error = "La version del motor de IA no coincide."; return false; }
                if (! check (api->CreateEnv (ORT_LOGGING_LEVEL_ERROR, "MonoBoyLab", &env))) return false;
            }
            OrtSessionOptions* opts = nullptr;
            if (! check (api->CreateSessionOptions (&opts))) return false;
            // Usa solo la mitad de la compu y sin "girar en vacío", para que FL siga sonando bien.
            const int threads = juce::jlimit (1, 4, juce::SystemStats::getNumPhysicalCpus() / 2);
            api->SetIntraOpNumThreads (opts, threads);
            api->SetInterOpNumThreads (opts, 1);
            api->AddSessionConfigEntry (opts, "session.intra_op.allow_spinning", "0");
            api->AddSessionConfigEntry (opts, "session.inter_op.allow_spinning", "0");
            api->SetSessionGraphOptimizationLevel (opts, ORT_ENABLE_ALL);
            const auto path = dir.getChildFile (modelName).getFullPathName();
           #if JUCE_WINDOWS
            const bool ok = check (api->CreateSession (env, path.toWideCharPointer(), opts, &session));
           #else
            const bool ok = check (api->CreateSession (env, path.toRawUTF8(), opts, &session));
           #endif
            api->ReleaseSessionOptions (opts);
            return ok;
        }

        // mix: 2 x segLen, mag: 4 x fbins x frames  ->  spec: 16 x fbins x frames, wave: 4 x 2 x segLen
        bool run (std::vector<float>& mix, std::vector<float>& mag, std::vector<float>& specOut, std::vector<float>& waveOut)
        {
            OrtMemoryInfo* mem = nullptr;
            if (! check (api->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &mem))) return false;
            const int64_t mixShape[] = { 1, 2, segLen };
            const int64_t magShape[] = { 1, 4, fbins, frames };
            OrtValue* in[2] = { nullptr, nullptr };
            OrtValue* out[2] = { nullptr, nullptr };
            bool ok = check (api->CreateTensorWithDataAsOrtValue (mem, mix.data(), mix.size() * sizeof (float), mixShape, 3,
                                                                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[0]))
                   && check (api->CreateTensorWithDataAsOrtValue (mem, mag.data(), mag.size() * sizeof (float), magShape, 4,
                                                                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[1]));
            const char* inNames[] = { "mix", "mag" };
            const char* outNames[] = { "spec", "wave" };
            if (ok) ok = check (api->Run (session, nullptr, inNames, in, 2, outNames, 2, out));
            if (ok)
            {
                float* s = nullptr; float* w = nullptr;
                ok = check (api->GetTensorMutableData (out[0], (void**) &s)) && check (api->GetTensorMutableData (out[1], (void**) &w));
                if (ok)
                {
                    specOut.assign (s, s + (size_t) 16 * fbins * frames);
                    waveOut.assign (w, w + (size_t) 4 * 2 * segLen);
                }
            }
            for (auto* v : in)  if (v != nullptr) api->ReleaseValue (v);
            for (auto* v : out) if (v != nullptr) api->ReleaseValue (v);
            api->ReleaseMemoryInfo (mem);
            return ok;
        }
    };

    Ort& ort() { static Ort o; return o; }
    std::mutex& ortMutex() { static std::mutex m; return m; }

    // Relleno "reflect" (igual que numpy/torch: sin repetir el borde)
    std::vector<float> reflectPad (const std::vector<float>& x, int left, int right)
    {
        const int n = (int) x.size();
        std::vector<float> y ((size_t) (n + left + right));
        auto at = [&] (int i)
        {
            if (n == 1) return x[0];
            const int period = 2 * (n - 1);
            i = ((i % period) + period) % period;
            return x[(size_t) (i < n ? i : period - i)];
        };
        for (int i = 0; i < (int) y.size(); ++i) y[(size_t) i] = at (i - left);
        return y;
    }

    struct Spectral
    {
        juce::dsp::FFT fft { 12 };
        std::vector<float> window, buf;
        Spectral() : window ((size_t) nfft), buf ((size_t) nfft * 2)
        {
            for (int i = 0; i < nfft; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / nfft));
        }

        // Igual que HTDemucs._spec: devuelve re/im de fbins x frames
        void spec (const float* x, std::vector<float>& re, std::vector<float>& im)
        {
            std::vector<float> v (x, x + segLen);
            const int pad = hop / 2 * 3;
            auto p1 = reflectPad (v, pad, pad + frames * hop - segLen);
            auto p2 = reflectPad (p1, nfft / 2, nfft / 2);
            re.assign ((size_t) fbins * frames, 0.0f);
            im.assign ((size_t) fbins * frames, 0.0f);
            const float norm = 1.0f / std::sqrt ((float) nfft);
            for (int t = 0; t < frames; ++t)
            {
                const int start = (t + 2) * hop;
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int i = 0; i < nfft; ++i) buf[(size_t) i] = p2[(size_t) (start + i)] * window[(size_t) i];
                fft.performRealOnlyForwardTransform (buf.data(), true);
                for (int k = 0; k < fbins; ++k)
                {
                    re[(size_t) k * frames + (size_t) t] = buf[(size_t) (2 * k)] * norm;
                    im[(size_t) k * frames + (size_t) t] = buf[(size_t) (2 * k + 1)] * norm;
                }
            }
        }

        // Igual que HTDemucs._ispec: suma el resultado (segLen muestras) en out
        void ispec (const float* re, const float* im, float* out)
        {
            const int pad = hop / 2 * 3;
            const int le = hop * frames + 2 * pad;
            const int nFr = frames + 4;
            const int tot = nfft + (nFr - 1) * hop;
            std::vector<float> y ((size_t) tot, 0.0f), w ((size_t) tot, 0.0f);
            const float scale = std::sqrt ((float) nfft);
            for (int f = 0; f < nFr; ++f)
            {
                const int t = f - 2;
                const int off = f * hop;
                for (int i = 0; i < nfft; ++i) w[(size_t) (off + i)] += window[(size_t) i] * window[(size_t) i];
                if (t < 0 || t >= frames) continue;
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int k = 0; k < fbins; ++k)
                {
                    const float r = re[(size_t) k * frames + (size_t) t] * scale, m = im[(size_t) k * frames + (size_t) t] * scale;
                    buf[(size_t) (2 * k)] = r; buf[(size_t) (2 * k + 1)] = m;
                    if (k > 0) { buf[(size_t) (2 * (nfft - k))] = r; buf[(size_t) (2 * (nfft - k) + 1)] = -m; }
                }
                fft.performRealOnlyInverseTransform (buf.data());
                for (int i = 0; i < nfft; ++i) y[(size_t) (off + i)] += buf[(size_t) i] * window[(size_t) i];
            }
            for (int i = 0; i < segLen; ++i)
            {
                const int idx = nfft / 2 + pad + i;
                if (idx < le + nfft / 2)
                    out[i] += y[(size_t) idx] / juce::jmax (1e-11f, w[(size_t) idx]);
            }
        }
    };
}

juce::Array<juce::File> AiSeparator::candidateFolders()
{
    juce::Array<juce::File> c;
    const auto env = juce::SystemStats::getEnvironmentVariable ("MONOBOY_IA_DIR", {});
    if (env.isNotEmpty()) c.add (juce::File (env));
    c.add (juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("MonoBoy-Lab").getChildFile ("IA"));
    c.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("MonoBoy-Lab").getChildFile ("IA"));
    c.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("IA"));
    c.add (juce::File::getSpecialLocation (juce::File::currentApplicationFile).getParentDirectory().getChildFile ("IA"));
    return c;
}

juce::File AiSeparator::findFolder()
{
    for (const auto& d : candidateFolders())
        if (folderLooksOk (d)) return d;
    return {};
}

bool AiSeparator::isAvailable() { return findFolder() != juce::File(); }

juce::AudioBuffer<float> AiSeparator::resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate)
{
    if (std::abs (fromRate - toRate) < 0.5) return in;
    const double ratio = fromRate / toRate;
    const int outLen = (int) std::floor (in.getNumSamples() / ratio);
    juce::AudioBuffer<float> out (in.getNumChannels(), outLen);
    const int lat = (int) std::lround (juce::WindowedSincInterpolator::getBaseLatency() / ratio);
    std::vector<float> tmp ((size_t) (outLen + lat));
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
    {
        juce::WindowedSincInterpolator interp;
        // ceros al final para que el interpolador no lea fuera y para compensar su retraso
        std::vector<float> src ((size_t) in.getNumSamples() + (size_t) (lat * ratio) + 512, 0.0f);
        std::copy (in.getReadPointer (ch), in.getReadPointer (ch) + in.getNumSamples(), src.begin());
        interp.process (ratio, src.data(), tmp.data(), outLen + lat);
        std::copy (tmp.begin() + lat, tmp.end(), out.getWritePointer (ch));
    }
    return out;
}

AiSeparator::Result AiSeparator::separate (const juce::AudioBuffer<float>& audioIn, double sampleRate,
                                           std::function<void (float)> progress, std::function<bool()> shouldStop)
{
    Result res;
    const auto dir = findFolder();
    if (dir == juce::File()) { res.error = "La IA no esta instalada."; return res; }

    std::lock_guard<std::mutex> guard (ortMutex()); // una separación a la vez
    auto& o = ort();
    if (! o.load (dir)) { res.error = o.error; return res; }

    // estéreo a 44.1 kHz
    juce::AudioBuffer<float> st (2, audioIn.getNumSamples());
    for (int ch = 0; ch < 2; ++ch)
        st.copyFrom (ch, 0, audioIn, juce::jmin (ch, audioIn.getNumChannels() - 1), 0, audioIn.getNumSamples());
    auto mix = resample (st, sampleRate, modelRate);
    const int n = mix.getNumSamples();
    if (n < 4410) { res.error = "El audio es muy corto."; return res; }

    // normalizar como Demucs (media y desviación de la mezcla mono)
    double sum = 0, sum2 = 0;
    for (int i = 0; i < n; ++i) { const double m = 0.5 * (mix.getSample (0, i) + mix.getSample (1, i)); sum += m; sum2 += m * m; }
    const double mean = sum / n;
    const double sd = juce::jmax (1e-8, std::sqrt (juce::jmax (0.0, sum2 / n - mean * mean) * n / juce::jmax (1, n - 1)));
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i) mix.setSample (ch, i, (float) ((mix.getSample (ch, i) - mean) / sd));

    // pedazos de 7.8 s que se enciman 25 %, mezclados con peso triangular
    const int stride = (int) (segLen * 0.75);
    std::vector<float> weight ((size_t) segLen);
    for (int i = 0; i < segLen; ++i)
        weight[(size_t) i] = (float) (i < segLen / 2 ? i + 1 : segLen - i) / (float) (segLen / 2);

    for (auto& s : res.stems) { s.setSize (2, n); s.clear(); }
    std::vector<float> sumW ((size_t) n, 0.0f);

    Spectral sp;
    std::vector<float> chunk ((size_t) 2 * segLen), mag ((size_t) 4 * fbins * frames), specOut, waveOut, re, im, tmp ((size_t) segLen);
    const int numChunks = (n <= segLen) ? 1 : 1 + (n - segLen + stride - 1) / stride;
    for (int c = 0; c < numChunks; ++c)
    {
        if (c > 0) juce::Thread::sleep (40); // respiro para el audio de FL
        if (shouldStop && shouldStop()) { res.error = "Cancelado"; return res; }
        if (progress) progress ((float) c / (float) numChunks);
        const int off = c * stride;
        const int len = juce::jmin (segLen, n - off);
        std::fill (chunk.begin(), chunk.end(), 0.0f);
        for (int ch = 0; ch < 2; ++ch)
            std::copy (mix.getReadPointer (ch) + off, mix.getReadPointer (ch) + off + len, chunk.begin() + ch * segLen);
        for (int ch = 0; ch < 2; ++ch)
        {
            sp.spec (chunk.data() + ch * segLen, re, im);
            std::copy (re.begin(), re.end(), mag.begin() + (size_t) (ch * 2) * fbins * frames);
            std::copy (im.begin(), im.end(), mag.begin() + (size_t) (ch * 2 + 1) * fbins * frames);
        }
        if (! o.run (chunk, mag, specOut, waveOut)) { res.error = o.error; return res; }

        const size_t plane = (size_t) fbins * frames;
        for (int s = 0; s < numSources; ++s)
            for (int ch = 0; ch < 2; ++ch)
            {
                std::copy (waveOut.begin() + (size_t) (s * 2 + ch) * segLen, waveOut.begin() + (size_t) (s * 2 + ch + 1) * segLen, tmp.begin());
                sp.ispec (specOut.data() + (size_t) (s * 4 + ch * 2) * plane, specOut.data() + (size_t) (s * 4 + ch * 2 + 1) * plane, tmp.data());
                auto* dst = res.stems[(size_t) s].getWritePointer (ch);
                for (int i = 0; i < len; ++i)
                {
                    const float wgt = numChunks == 1 ? 1.0f : weight[(size_t) i];
                    dst[off + i] += tmp[(size_t) i] * wgt;
                }
            }
        for (int i = 0; i < len; ++i) sumW[(size_t) (off + i)] += numChunks == 1 ? 1.0f : weight[(size_t) i];
    }

    for (auto& s : res.stems)
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = s.getWritePointer (ch);
            for (int i = 0; i < n; ++i) d[i] = (float) (d[i] / juce::jmax (1e-8f, sumW[(size_t) i]) * sd + mean);
        }
    if (progress) progress (1.0f);
    res.ok = true;
    return res;
}
