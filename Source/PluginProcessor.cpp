#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>
#include <vector>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mutex>
 #pragma comment(lib, "mfplat.lib")
 #pragma comment(lib, "mfreadwrite.lib")
 #pragma comment(lib, "mfuuid.lib")
 #ifdef min
  #undef min
 #endif
 #ifdef max
  #undef max
 #endif
#endif

#if JUCE_WINDOWS
//==============================================================================
// v0.84: lector MP4/ALAC/AAC via Windows Media Foundation. Sin esto, las
// referencias .m4a/.alac no se pueden abrir ni analizar (JUCE no trae
// formato MP4). Solo Windows (target del plugin); en otro SO el formato
// simplemente no se registra. Los tags de estos archivos quedan vacios:
// BPM/Key/LUFS/RMS se calculan del audio igual que con cualquier formato.
namespace
{
class MediaFoundationReader final : public juce::AudioFormatReader
{
public:
    MediaFoundationReader (const juce::File& file, MediaFoundationAudioFormat& ownerFormat)
        : juce::AudioFormatReader (nullptr, "MediaFoundation")
    {
        ownerFormat_ = &ownerFormat;
        comInitialised_ = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));
        static std::once_flag mfOnce;
        std::call_once (mfOnce, [] { MFStartup (MF_VERSION, MFSTARTUP_FULL); });

        if (FAILED (MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader_))
            || reader_ == nullptr)
            return;

        IMFMediaType* nativeType = nullptr;
        if (FAILED (reader_->GetNativeMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &nativeType))
            || nativeType == nullptr)
            return;

        UINT32 ch = 0, sr = 0;
        const bool gotCh = SUCCEEDED (nativeType->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &ch));
        const bool gotSr = SUCCEEDED (nativeType->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr));
        nativeType->Release();
        nativeType = nullptr;
        if (! gotCh || ! gotSr || ch == 0 || sr == 0)
            return;

        IMFMediaType* outType = nullptr;
        if (FAILED (MFCreateMediaType (&outType)) || outType == nullptr)
            return;
        outType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
        outType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, ch);
        outType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        outType->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
        outType->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        const HRESULT hrType = reader_->SetCurrentMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, outType);
        outType->Release();
        if (FAILED (hrType))
            return;

        numChannels = int (ch);
        sampleRate = double (sr);
        bitsPerSample = 32;
        usesFloatingPointData = true;

        PROPVARIANT pv {};
        if (SUCCEEDED (reader_->GetPresentationAttribute (MF_SOURCE_READER_FIRST_AUDIO_STREAM, MF_PD_DURATION, &pv))
            && pv.vt == VT_UI8 && pv.uhVal.QuadPart > 0)
            lengthInSamples = juce::int64 (pv.uhVal.QuadPart) * juce::int64 (sr) / 10000000;
        PropVariantClear (&pv);

        usable_ = true;
    }

    ~MediaFoundationReader() override
    {
        unlockBuffer();
        if (currentBuffer_ != nullptr) { currentBuffer_->Release(); currentBuffer_ = nullptr; }
        if (reader_ != nullptr)        { reader_->Release();        reader_ = nullptr; }
        if (comInitialised_) CoUninitialize();
    }

    bool isUsable() const { return usable_; }

    bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                      juce::int64 startSampleInFile, int numSamples) override
    {
        const int channels = juce::jmin (numDestChannels, int (numChannels));
        auto destPtr = [&] (int ch, int done) -> float*
        {
            return destChannels[ch] != nullptr
                        ? reinterpret_cast<float*> (destChannels[ch]) + startOffsetInDestBuffer + done
                        : nullptr;
        };

        if (! usable_ || reader_ == nullptr)
        {
            for (int ch = 0; ch < channels; ++ch)
                if (auto* dst = destPtr (ch, 0))
                    std::fill (dst, dst + numSamples, 0.0f);
            return false;
        }
        if (startSampleInFile != nextSample_)
            seekTo (startSampleInFile);

        int done = 0;
        while (done < numSamples)
        {
            if (pendingGap_ > 0)
            {
                const int n = juce::jmin (pendingGap_, numSamples - done);
                for (int ch = 0; ch < channels; ++ch)
                    if (auto* dst = destPtr (ch, done))
                        std::fill (dst, dst + n, 0.0f);
                pendingGap_ -= n;
                nextSample_ += n;
                done += n;
                continue;
            }
            if (bufferOffset_ >= bufferFrames_)
            {
                if (! fillBuffer())
                    break;
            }
            const int frames = juce::jmin (bufferFrames_ - bufferOffset_, numSamples - done);
            for (int ch = 0; ch < channels; ++ch)
            {
                float* dst = destPtr (ch, done);
                if (dst == nullptr)
                    continue;
                const float* src = bufferData_ + size_t (bufferOffset_) * size_t (numChannels) + size_t (ch);
                for (int i = 0; i < frames; ++i)
                    dst[i] = src[size_t (i) * size_t (numChannels)];
            }
            bufferOffset_ += frames;
            nextSample_ += frames;
            done += frames;
        }
        if (done < numSamples)
        {
            for (int ch = 0; ch < channels; ++ch)
                if (auto* dst = destPtr (ch, done))
                    std::fill (dst, dst + (numSamples - done), 0.0f);
        }
        return done > 0;
    }
private:
    void unlockBuffer()
    {
        if (lockedBuffer_ != nullptr)
        {
            lockedBuffer_->Unlock();
            lockedBuffer_ = nullptr;
        }
        bufferData_ = nullptr;
        bufferFrames_ = 0;
        bufferOffset_ = 0;
    }

    void seekTo (juce::int64 target)
    {
        unlockBuffer();
        if (currentBuffer_ != nullptr) { currentBuffer_->Release(); currentBuffer_ = nullptr; }
        pendingGap_ = 0;
        nextSample_ = target;
        reader_->Flush (MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        PROPVARIANT pv {};
        pv.vt = VT_I8;
        pv.hVal.QuadPart = target * 10000000 / juce::int64 (sampleRate > 0.0 ? sampleRate : 1.0);
        reader_->SetCurrentPosition (GUID_NULL, pv);
        PropVariantClear (&pv);
    }

    // Lee el proximo buffer de MF; recorta por timestamp y rellena huecos.
    bool fillBuffer()
    {
        unlockBuffer();
        if (currentBuffer_ != nullptr) { currentBuffer_->Release(); currentBuffer_ = nullptr; }
        while (true)
        {
            IMFSample* sample = nullptr;
            DWORD flags = 0;
            LONGLONG ts100 = 0;
            const HRESULT hr = reader_->ReadSample (MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &ts100, &sample);
            if (FAILED (hr) || sample == nullptr)
            {
                if (sample != nullptr) sample->Release();
                return false;
            }
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            {
                sample->Release();
                return false;
            }
            IMFMediaBuffer* contig = nullptr;
            BYTE* data = nullptr;
            DWORD maxLen = 0, curLen = 0;
            const bool ok = SUCCEEDED (sample->ConvertToContiguousBuffer (&contig))
                         && contig != nullptr
                         && SUCCEEDED (contig->Lock (&data, &maxLen, &curLen));
            if (! ok)
            {
                if (contig != nullptr) contig->Release();
                sample->Release();
                return false;
            }
            const juce::int64 bufStart = ts100 * juce::int64 (sampleRate) / 10000000;
            const int frames = numChannels > 0 ? int (curLen) / (int (numChannels) * int (sizeof (float))) : 0;
            if (frames == 0)
            {
                contig->Unlock();
                contig->Release();
                sample->Release();
                continue;
            }
            if (bufStart + frames <= nextSample_) // buffer ya pasado: descartar
            {
                contig->Unlock();
                contig->Release();
                sample->Release();
                continue;
            }
            lockedBuffer_ = contig;
            currentBuffer_ = sample;
            bufferData_ = reinterpret_cast<const float*> (data);
            bufferFrames_ = frames;
            bufferOffset_ = bufStart < nextSample_ ? int (nextSample_ - bufStart) : 0;
            if (bufStart > nextSample_)
                pendingGap_ = int (bufStart - nextSample_);
            return true;
        }
    }

    IMFSourceReader* reader_ = nullptr;
    IMFMediaBuffer* lockedBuffer_ = nullptr;
    IMFSample* currentBuffer_ = nullptr;
    const float* bufferData_ = nullptr;
    int bufferFrames_ = 0;
    int bufferOffset_ = 0;
    int pendingGap_ = 0;
    juce::int64 nextSample_ = 0;
    bool usable_ = false;
    bool comInitialised_ = false;
    MediaFoundationAudioFormat* ownerFormat_ = nullptr;
};
} // namespace

MediaFoundationAudioFormat::MediaFoundationAudioFormat()
    : juce::AudioFormat ("Media Foundation (MP4/ALAC/AAC)", ".m4a .mp4 .alac .aac .m4b")
{
}

juce::Array<int> MediaFoundationAudioFormat::getPossibleSampleRates()
{
    return { 8000, 11025, 12000, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
}

juce::Array<int> MediaFoundationAudioFormat::getPossibleBitDepths()
{
    return { 16, 24, 32 };
}

bool MediaFoundationAudioFormat::canDoStereo()
{
    return true;
}

bool MediaFoundationAudioFormat::canDoMono()
{
    return true;
}

juce::AudioFormatReader* MediaFoundationAudioFormat::createReaderFor (juce::InputStream* input, bool)
{
    if (input == nullptr)
        return nullptr;
    auto* fis = dynamic_cast<juce::FileInputStream*> (input);
    if (fis == nullptr)
        return nullptr;
    auto* reader = new MediaFoundationReader (fis->getFile(), *this);
    if (! reader->isUsable())
    {
        delete reader;
        return nullptr;
    }
    return reader;
}

juce::AudioFormatWriter* MediaFoundationAudioFormat::createWriterFor (juce::OutputStream*, double, unsigned int, int, const juce::StringPairArray&, int)
{
    return nullptr;
}
#endif // JUCE_WINDOWS

//==============================================================================
namespace
{
    // Offline Integrated LUFS (ITU-R BS.1770 / EBU R128) for a slice of a
    // reference buffer. Runs on the message thread only (load / Match), never
    // on the audio thread. Returns -120 when the slice cannot be measured.
    float measureIntegratedLufs (const juce::AudioBuffer<float>& audio,
                                 double sampleRate,
                                 double startSec,
                                 double endSec)
    {
        const int totalSamples = audio.getNumSamples();
        const int channels = juce::jlimit (1, 2, audio.getNumChannels());
        if (totalSamples < 2 || sampleRate <= 0.0)
            return -120.0f;

        int startSample = int (std::llround (juce::jmax (0.0, startSec) * sampleRate));
        int endSample   = int (std::llround (juce::jmax (0.0, endSec) * sampleRate));
        startSample = juce::jlimit (0, totalSamples - 1, startSample);
        endSample   = juce::jlimit (startSample + 1, totalSamples, endSample);

        if (endSample - startSample < 1)
            return -120.0f;

        ebur128_state* state = ebur128_init (unsigned (channels),
                                             (unsigned long) std::llround (sampleRate),
                                             int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
        if (state == nullptr)
            return -120.0f;

        constexpr int chunkFrames = 4096;
        std::vector<float> interleaved (size_t (chunkFrames * channels), 0.0f);

        for (int pos = startSample; pos < endSample;)
        {
            const int num = juce::jmin (chunkFrames, endSample - pos);
            for (int i = 0; i < num; ++i)
            {
                interleaved[size_t (i * channels)] = audio.getSample (0, pos + i);
                if (channels > 1)
                    interleaved[size_t (i * channels + 1)] = audio.getSample (1, pos + i);
            }

            if (ebur128_add_frames_float (state, interleaved.data(), size_t (num)) != EBUR128_SUCCESS)
            {
                ebur128_destroy (&state);
                return -120.0f;
            }
            pos += num;
        }

        double lufs = -120.0;
        const bool ok = ebur128_loudness_global (state, &lufs) == EBUR128_SUCCESS
                        && std::isfinite (lufs) && lufs > -119.0;
        ebur128_destroy (&state);
        return ok ? float (lufs) : -120.0f;
    }

    // A region is "marked" when it does not span the whole file and is long
    // enough for the gated Integrated measurement (>= 400 ms).
    bool markedRegionFor (const SpectrumProcessor::Reference& reference,
                          double& startSec, double& endSec)
    {
        const double duration = reference.durationSec();
        if (duration <= 0.0)
            return false;

        startSec = juce::jlimit (0.0, duration, reference.regionStartSec);
        endSec   = juce::jlimit (startSec, duration, reference.regionEndSec);
        if (endSec <= startSec + 0.05)
        {
            startSec = 0.0;
            endSec = duration;
        }

        const bool fullTrack = startSec <= 0.05 && endSec >= duration - 0.05;
        const bool longEnough = (endSec - startSec) >= 0.4;
        return ! fullTrack && longEnough;
    }

    // LUFS used by Match for one reference: marked region if present, else the
    // cached full-song Integrated LUFS, else the legacy mean level.
    float matchLufsFor (const SpectrumProcessor::Reference& reference)
    {
        double startSec = 0.0, endSec = 0.0;
        if (markedRegionFor (reference, startSec, endSec))
        {
            const float regionLufs = measureIntegratedLufs (reference.audio,
                                                            reference.sampleRate,
                                                            startSec, endSec);
            if (std::isfinite (regionLufs) && regionLufs > -119.0f)
                return regionLufs;
        }

        if (std::isfinite (reference.integratedLufsDb) && reference.integratedLufsDb > -119.0f)
            return reference.integratedLufsDb;

        const float fullLufs = measureIntegratedLufs (reference.audio,
                                                      reference.sampleRate,
                                                      0.0, reference.durationSec());
        if (std::isfinite (fullLufs) && fullLufs > -119.0f)
            return fullLufs;

        return reference.levelDb;
    }
}

//==============================================================================
// Hilo de consumo del espectrograma: vacia la FIFO cada ~8 ms aunque el
// editor este oculto o minimizado (antes solo corria con el timer de la UI, y
// al ocultarse la ventana la FIFO se llenaba y se descartaban muestras).
struct SpectrumProcessor::SpecDrainThread : juce::Thread
{
    explicit SpecDrainThread (SpectrumProcessor& o) : juce::Thread ("Spectrogram drain"), owner (o) {}

    void run() override
    {
        while (! threadShouldExit())
        {
            owner.drainSpectrogram();
            wait (owner.spectrogramUiActive() ? 8 : 50); // v0.84 opt: dormido sin espectrograma a la vista
        }
    }

    SpectrumProcessor& owner;
};

SpectrumProcessor::SpectrumProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    // v0.84 opt CPU: precarga de la tabla paramCache (ver PluginProcessor.h).
    for (auto* p : getParameters())
    {
        if (p == nullptr)
            continue;
        auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p);
        if (withId == nullptr)
            continue; // sin id JUCE: queda el camino original en param()
        const juce::String& pid = withId->paramID;
        if (pid.isEmpty())
            continue;
        const std::string key (pid.toRawUTF8());
        size_t h = 1469598103934665603ull;
        for (unsigned char c : key) { h ^= size_t (c); h *= 1099511628211ull; }
        size_t slot = h & (paramCache.size() - 1);
        while (paramCache[slot].raw != nullptr)
        {
            if (paramCache[slot].id == key)
                break;
            slot = (slot + 1) & (paramCache.size() - 1);
        }
        if (paramCache[slot].raw == nullptr)
        {
            paramCache[slot].id = key;
            paramCache[slot].raw = apvts.getRawParameterValue (pid);
        }
    }

    specThread = std::make_unique<SpecDrainThread> (*this);
    specThread->startThread (juce::Thread::Priority::normal);
}

SpectrumProcessor::~SpectrumProcessor()
{
    if (specThread)
        specThread->stopThread (2000);
    if (loudnessState)
        ebur128_destroy (&loudnessState);
    if (refLoudnessState)
        ebur128_destroy (&refLoudnessState);
    if (loudnessStateL)
        ebur128_destroy (&loudnessStateL);
    if (loudnessStateR)
        ebur128_destroy (&loudnessStateR);
}

void SpectrumProcessor::releaseResources()
{
    // Clean up any resources allocated in prepareToPlay
    specClearPending.store (true);
    dr.reset();
    phaseScope.reset();
    vuPpm.reset();
    movingRms.reset();
    peakMeter.reset();
}

//==============================================================================
// v0.84: coeficientes FIR sinc con ventana Blackman para la fase lineal de
// escucha (HP/LP/BP de monitor). La longitud crece con la pendiente hasta
// 1023 taps (retardo de grupo ~511 muestras solo en la escucha filtrada).
static int firTapsForSlope (int idx)
{
    static const int taps[] = { 255, 383, 511, 767, 1023, 1023, 1023, 1023 };
    return taps[juce::jlimit (0, 7, idx)];
}

static std::vector<float> makeFirLowPassRaw (double sr, double fc, int taps, bool normalizeDc)
{
    std::vector<float> h; h.resize (size_t (taps));
    const int mid = taps / 2;
    const double n1 = juce::jmax (1, taps - 1);
    double sum = 0.0;
    for (int i = 0; i < taps; ++i)
    {
        const double m = double (i - mid);
        const double x = 2.0 * fc / sr * m;
        const double sinc = std::abs (x) < 1.0e-12 ? 1.0
            : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
        const double ph = juce::MathConstants<double>::twoPi * double (i) / n1;
        const double win = 0.42 - 0.5 * std::cos (ph) + 0.08 * std::cos (2.0 * ph);
        h[size_t (i)] = float (2.0 * fc / sr * sinc * win);
        sum += double (h[size_t (i)]);
    }
    if (normalizeDc && std::abs (sum) > 1.0e-12)
        for (auto& v : h)
            v = float (v / sum);
    return h;
}

static std::vector<float> makeFirHighPassCoeffs (double sr, double fc, int taps)
{
    auto h = makeFirLowPassRaw (sr, fc, taps, false);
    const int mid = taps / 2;
    for (int i = 0; i < taps; ++i)
        h[size_t (i)] = float ((i == mid ? 1.0 : 0.0) - double (h[size_t (i)]));
    double alt = 0.0; // respuesta en Nyquist: normalizar ahi
    for (int i = 0; i < taps; ++i)
        alt += double (h[size_t (i)]) * ((i & 1) != 0 ? -1.0 : 1.0);
    if (std::abs (alt) > 1.0e-9)
        for (auto& v : h)
            v = float (v / std::abs (alt));
    return h;
}

static std::vector<float> makeFirBandPassCoeffs (double sr, double lo, double hi, double fc, int taps)
{
    auto a = makeFirLowPassRaw (sr, hi, taps, false);
    auto b = makeFirLowPassRaw (sr, lo, taps, false);
    std::vector<float> h; h.resize (size_t (taps));
    for (int i = 0; i < taps; ++i)
        h[size_t (i)] = float (double (a[size_t (i)]) - double (b[size_t (i)]));
    const double w = juce::MathConstants<double>::twoPi * fc / sr; // normalizar a 0 dB en el centro
    double re = 0.0, im = 0.0;
    for (int i = 0; i < taps; ++i)
    {
        re += double (h[size_t (i)]) * std::cos (w * double (i));
        im -= double (h[size_t (i)]) * std::sin (w * double (i));
    }
    const double mag = std::sqrt (re * re + im * im);
    if (mag > 1.0e-9)
        for (auto& v : h)
            v = float (v / mag);
    return h;
}

// v0.23 fix: kernel sinc enventanado (Kaiser beta6.5) para el re-muestreo
// de la referencia. Validado por simulacion: +-0.004 dB hasta20k y
// espurios < -67 dB (44.1<->48), contra el droop de -1 a -3 dB del
// Catmull-Rom anterior. Cada fase se normaliza a suma1 (ganancia DC=1).
void SpectrumProcessor::rebuildResampleTable (double srIn, double srOut)
{
    resampleTableSrIn = srIn;
    resampleTableSrOut = srOut;
    if (srIn <= 0.0 || srOut <= 0.0)
    {
        resampleTable.clear();
        return;
    }
    const double scale = juce::jmin (1.0, srOut / srIn);
    const int half = kResTaps / 2;
    const double dmax = half + 0.5;
    const double beta = 6.5;
    auto i0 = [] (double x)
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 60; ++k)
        {
            t *= (x * 0.5) * (x * 0.5) / double (k * k);
            s += t;
        }
        return s;
    };
    const double i0Beta = i0 (beta);
    resampleTable.assign (size_t (kResPhases) * kResTaps, 0.0f);
    for (int q = 0; q < kResPhases; ++q)
    {
        const double u = double (q) / double (kResPhases);
        float* w = resampleTable.data() + size_t (q) * size_t (kResTaps);
        double sum = 0.0;
        for (int j = 0; j < kResTaps; ++j)
        {
            const double d = u - double (j - half);
            const double x = scale * d;
            const double sinc = std::abs (x) < 1.0e-12 ? 1.0
                : std::sin (juce::MathConstants<double>::pi * x)
                / (juce::MathConstants<double>::pi * x);
            const double a = std::abs (d) / dmax;
            const double wk = a <= 1.0
                ? i0 (beta * std::sqrt (1.0 - a * a)) / i0Beta : 0.0;
            w[j] = float (sinc * wk);
            sum += w[j];
        }
        if (std::abs (sum) > 1.0e-12)
            for (int j = 0; j < kResTaps; ++j)
                w[j] = float (w[j] / sum);
    }
}

// v0.43: DR14 por canal (definicion publica de Pleasurize).
//   pow = potencia media de cada bloque de 3 s; pk = pico de muestra de cada bloque.
//   RMS = raiz de la media de potencia del 20 % de bloques mas fuertes.
//   Pico = segundo pico mas alto del audio (evita un pico aislado).
//   DR_canal = 20*log10(pico / RMS). DR final = promedio de L y R.
// v0.84 (auditoria): scratch pre-reservados en prepareToPlay; antes las
// copias por valor allocaban en el hilo de audio cada 3 s. Mismos valores:
// se copia, se ordena descendente y se suma en el mismo orden que antes.
static float dr14Channel (const std::vector<float>& powIn, const std::vector<float>& pkIn,
                          std::vector<float>& pow, std::vector<float>& pk)
{
    const size_t N = powIn.size();
    if (N < 5 || pkIn.size() != N) return -100.0f;
    pow = powIn;
    pk = pkIn;
    std::sort (pow.begin(), pow.end(), std::greater<float>());
    const size_t n = juce::jmax ((size_t) 1, (size_t) std::ceil (0.2 * (double) N));
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) s += pow[i];
    const double rms = std::sqrt (s / (double) n);
    std::sort (pk.begin(), pk.end(), std::greater<float>());
    const double peak2 = pk[1];
    if (rms < 1.0e-6 || peak2 < 1.0e-6) return -100.0f;   // silencio
    return (float) (20.0 * std::log10 (peak2 / rms));
}

static float dr14Mix (const std::vector<float>& powL, const std::vector<float>& powR,
                      const std::vector<float>& pkL, const std::vector<float>& pkR,
                      std::vector<float>& scratchPow, std::vector<float>& scratchPk)
{
    const float dl = dr14Channel (powL, pkL, scratchPow, scratchPk), dr = dr14Channel (powR, pkR, scratchPow, scratchPk);
    if (dl <= -99.0f || dr <= -99.0f) return -100.0f;
    return 0.5f * (dl + dr);
}

// v0.78: (re)crea los estados ebur128 de mezcla (con LRA) y mono L/R.
// Se llama desde prepareToPlay y, ante un reset pedido por la UI, desde el
// hilo de audio una sola vez (accion rara del usuario; ver processBlock).
void SpectrumProcessor::initLoudnessStates (double srToUse)
{
    if (loudnessState)     ebur128_destroy (&loudnessState);
    if (loudnessStateL)    ebur128_destroy (&loudnessStateL);
    if (loudnessStateR)    ebur128_destroy (&loudnessStateR);
    loudnessState = loudnessStateL = loudnessStateR = nullptr;

    const double srSafe = srToUse > 0.0 ? srToUse : 44100.0;
    loudnessChannels = juce::jlimit (1, 2, getTotalNumInputChannels());
    loudnessState = ebur128_init (unsigned (loudnessChannels),
                                  (unsigned long) std::llround (srSafe),
                                  int (EBUR128_MODE_TRUE_PEAK | EBUR128_MODE_S | EBUR128_MODE_I
                                       | EBUR128_MODE_LRA | EBUR128_MODE_HISTOGRAM));
    loudnessStateL = ebur128_init (1, (unsigned long) std::llround (srSafe),
                                   int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
    loudnessStateR = ebur128_init (1, (unsigned long) std::llround (srSafe),
                                   int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
}

// v0.78: cero todas las estadisticas de la medicion LUFS/QC/fase.
void SpectrumProcessor::resetMeasurementStats (double srToUse)
{
    (void) srToUse;
    measSamples = 0;
    measSqL = measSqR = measSumL = measSumR = 0.0;
    measPeakL = measPeakR = measTruePeakLin = 0.0f;
    tpOverCeilingCount = tpOver0Count = 0;
    detPrev1L = detPrev2L = detPrev1R = detPrev2R = 0.0f;
    detInit = false;
    silenceRunSamples = 0;
    longestSilenceSamples = 0;
    silenceCounted = false;
    silenceGapCount = 0;
    clickCountL = clickCountR = 0;
    clickMaxLin = 0.0f;
    lastClickSec = -1.0;
    chkCorrMinVal = 1.0f;
    chkBelow0Sec = chkBelow02SecVal = chkMonoDropMax = 0.0;
    chkSideEnergy = chkTotalEnergy = 0.0;
    loudnessSamples = 0;
    loudnessQueryCounter = 0;
    loudnessWarmMSeen = loudnessWarmSSeen = false;

    meterLufs.store (-120.0f, std::memory_order_relaxed);
    meterLufsShort.store (-120.0f, std::memory_order_relaxed);
    meterLufsIntegrated.store (-120.0f, std::memory_order_relaxed);
    meterLra.store (-120.0f, std::memory_order_relaxed);
    lufsMomentaryMax.store (-120.0f, std::memory_order_relaxed);
    lufsMomentaryMaxSec.store (0.0f, std::memory_order_relaxed);
    lufsShortMax.store (-120.0f, std::memory_order_relaxed);
    lufsShortMaxSec.store (0.0f, std::memory_order_relaxed);
    loudnessElapsedSec.store (0.0, std::memory_order_relaxed);
    meterLufsL.store (-120.0f, std::memory_order_relaxed);
    meterLufsR.store (-120.0f, std::memory_order_relaxed);
    measPeakDbL.store (-120.0f, std::memory_order_relaxed);
    measPeakDbR.store (-120.0f, std::memory_order_relaxed);
    measRmsDbL.store (-120.0f, std::memory_order_relaxed);
    measRmsDbR.store (-120.0f, std::memory_order_relaxed);
    measCrestDbL.store (-120.0f, std::memory_order_relaxed);
    measCrestDbR.store (-120.0f, std::memory_order_relaxed);
    measTruePeakDb.store (-120.0f, std::memory_order_relaxed);
    measTruePeakOverCeiling.store (0, std::memory_order_relaxed);
    measTruePeakOver0.store (0, std::memory_order_relaxed);
    qcDcLinL.store (0.0, std::memory_order_relaxed);
    qcDcLinR.store (0.0, std::memory_order_relaxed);
    qcDcDbL.store (-120.0f, std::memory_order_relaxed);
    qcDcDbR.store (-120.0f, std::memory_order_relaxed);
    qcLongestSilenceSec.store (0.0, std::memory_order_relaxed);
    qcSilenceGaps.store (0, std::memory_order_relaxed);
    qcClicksL.store (0, std::memory_order_relaxed);
    qcClicksR.store (0, std::memory_order_relaxed);
    qcClickMaxDb.store (-120.0f, std::memory_order_relaxed);
    qcLastClickSec.store (-1.0, std::memory_order_relaxed);
    chkCorrMin.store (1.0f, std::memory_order_relaxed);
    chkBelowZeroSec.store (0.0, std::memory_order_relaxed);
    chkBelow02Sec.store (0.0, std::memory_order_relaxed);
    chkMonoDropDb.store (0.0f, std::memory_order_relaxed);
    chkSideRatio.store (0.0f, std::memory_order_relaxed);
}

void SpectrumProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    const double currentSampleRate = sr > 0.0 ? sr : 44100.0;
    sampleRate.store (currentSampleRate);
    drPowL.clear(); drPowR.clear(); drPkL.clear(); drPkR.clear();
    drPowL.reserve (1201); drPowR.reserve (1201); drPkL.reserve (1201); drPkR.reserve (1201);
    drScratchPow.reserve (1201); drScratchPk.reserve (1201);
    refLoudScratch.resize (size_t (juce::jmax (8192, samplesPerBlock)) * 2); // v0.84: sin resize en audio
    // v0.84: tamano fijo de la onda de mezcla (sin realloc en audio ni al
    // cargar referencias; ver createReferenceFromFile). Solo si difiere.
    if (mixWaveMin.size() != 2048) mixWaveMin.assign (2048, 0.0f);
    if (mixWaveMax.size() != 2048) mixWaveMax.assign (2048, 0.0f);
    drAccL = drAccR = 0.0;
    drPkAccL = drPkAccR = 0.0f;
    drBlockN = 0;
    vizDrDb.store (-100.0f, std::memory_order_relaxed);

    fifo.reset();
    quietInputSamples.store (0, std::memory_order_relaxed);
    analysisDropped.store (0, std::memory_order_relaxed);
    {
        const juce::ScopedLock lock (refsLock); // v0.84: idem que abajo (active)
        refPosition = 0;
    }

    ensureLatencyBuffers();
    std::fill (latencyMix.begin(), latencyMix.end(), 0.0f);
    std::fill (latencyRef.begin(), latencyRef.end(), 0.0f);
    latencyWritePos.store (0);
    lastLatencyScoreValue.store (0.0f);

    initLoudnessStates (currentSampleRate);

    // v0.23 fix: el estado de la referencia se recrea en el primer bloque
    // con el archivo y el SR actuales (ver processBlock).
    if (refLoudnessState)
        ebur128_destroy (&refLoudnessState);
    refLoudnessState = nullptr;
    refLoudnessOwner = nullptr;
    refLoudnessChannels = 0;
    refLoudnessSamples = 0;
    refLoudGateSeen = false; refLoudnessQueryCounter = 0; // tier B
    refLufsIntegratedLive.store (-120.0f, std::memory_order_relaxed);
    refTruePeakLiveDb.store (-120.0f, std::memory_order_relaxed); // v0.84

    // v0.23 fix: precarga la tabla de re-muestreo si ya hay referencia.
    // v0.84 (auditoria): antes leia `active` sin lock; ahora copia el
    // shared_ptr bajo refsLock y lo mantiene vivo durante la precarga.
    {
        std::shared_ptr<Reference> refCopy;
        {
            const juce::ScopedLock lock (refsLock);
            refCopy = active;
        }
        if (refCopy != nullptr)
            rebuildResampleTable (refCopy->sampleRate, currentSampleRate);
    }

    rmsHistory.assign (size_t (std::max (1.0, std::round (currentSampleRate * 0.3))), 0.0f);
    rmsIndex = rmsCount = 0;
    loudnessSamples = 0;
    loudnessQueryCounter = 0;
    loudnessWarmMSeen = false;
    loudnessWarmSSeen = false;
    rmsSum = 0;
    peakEnvelope = truePeakEnvelope = 0;
    peakHoldRemaining = truePeakHoldRemaining = 0;

    meterPeak.store (0);
    meterTruePeak.store (0);
    meterPeakMax.store (0);
    meterTruePeakMax.store (0);
    resetMeterPeaks.store (false);
    meterRms.store (0);
    meterLufs.store (-120);
    meterLufsShort.store (-120);
    meterLufsIntegrated.store (-120);
    pendingSamplePeak.store (0);
    pendingTruePeak.store (0);
    pendingPeakL.store (0);
    pendingPeakR.store (0);

    // Prepare all DSP objects
    specClearPending.store (true);
    dr.prepare (currentSampleRate);
    phaseScope.prepare (currentSampleRate);
    vuPpm.prepare (currentSampleRate);
    // v0.45: RMS movil. Unica asignacion de memoria aqui (prepareToPlay);
    // el hilo de audio solo procesa y reaplica cambios de ventana/suavizado.
    movingRms.prepare (currentSampleRate,
                       param (ParamIDs::vuMeterRmsWindowMs),
                       param (ParamIDs::vuMeterRmsSmoothingMs),
                       1000.0f);
    lastRmsWindowMs = param (ParamIDs::vuMeterRmsWindowMs);
    lastRmsSmoothingMs = param (ParamIDs::vuMeterRmsSmoothingMs);
    peakMeter.prepare (currentSampleRate);

    // v0.78: medicion nueva + buffers de la senal de test del VU.
    resetMeasurementStats (currentSampleRate);
    vuTestL.assign (size_t (juce::jmax (8192, samplesPerBlock)), 0.0f);
    vuTestR.assign (size_t (juce::jmax (8192, samplesPerBlock)), 0.0f);
    vuTestPhase = 0.0;
    vuTestBurstPos = 0;
    for (auto& f : monitorFilters) f.reset();
    monCacheHpKey = monCacheLpKey = monCacheBpKey = -1.0f;
    monCacheHpQKey = monCacheLpQKey = monCacheBpQKey = -1.0f; // v0.81
    monCacheSlopeKey = -1; // v0.83
    {   // v0.84: FIRs de fase lineal (1 canal c/u, L/R por separado)
        juce::dsp::ProcessSpec spec;
        spec.sampleRate = currentSampleRate;
        spec.maximumBlockSize = juce::uint32 (juce::jmax (1, samplesPerBlock));
        spec.numChannels = 1;
        for (int ch = 0; ch < 2; ++ch)
        {
            monFirHp[ch].prepare (spec); monFirLp[ch].prepare (spec); monFirBp[ch].prepare (spec);
            monFirHp[ch].reset(); monFirLp[ch].reset(); monFirBp[ch].reset();
        }
        monFirHpKey = monFirLpKey = monFirBpKey = -1.0f;
        monFirHpQKey = monFirLpQKey = monFirBpQKey = -1.0f;
        monFirSlopeKey = -1; monFirPhaseKey = false; monFirLastBuildMs = 0;
    }

}

bool SpectrumProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

//==============================================================================
void SpectrumProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Denormal-free DSP for the whole block (metering, ebur128, reference).
    const DspFtzScope ftzScope;
    juce::ScopedNoDenormals noDenormals;
    midi.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    // v0.84 (glitches): telemetria de duracion de bloque para el log.
    struct BlockTimer
    {
        SpectrumProcessor& self;
        int numSamples;
        double startMs;
        ~BlockTimer()
        {
            const double ms = juce::Time::getMillisecondCounterHiRes() - startMs;
            if (ms > self.audioBlockMaxMs.load (std::memory_order_relaxed))
                self.audioBlockMaxMs.store (ms, std::memory_order_relaxed);
            const double sr = juce::jmax (1.0, self.sampleRate.load (std::memory_order_relaxed));
            if (ms > double (numSamples) * 1000.0 / sr)
                self.audioBlocksOverBudget.fetch_add (1, std::memory_order_relaxed);
        }
    };
    BlockTimer blockTimer { *this, numSamples, juce::Time::getMillisecondCounterHiRes() };

    ensureLatencyBuffers();

    // v0.78: reset REAL de LUFS pedido por la UI (recrea ebur128 aca, en el
    // hilo que posee el estado, una sola vez) y reset del chequeo de fase.
    if (loudnessResetRequested.exchange (false, std::memory_order_relaxed))
    {
        initLoudnessStates (sampleRate.load());
        resetMeasurementStats (sampleRate.load());
    }
    if (chkResetRequested.exchange (false, std::memory_order_relaxed))
    {
        chkCorrMinVal = 1.0f;
        chkBelow0Sec = chkBelow02SecVal = chkMonoDropMax = 0.0;
        chkSideEnergy = chkTotalEnergy = 0.0;
        chkCorrMin.store (1.0f, std::memory_order_relaxed);
        chkBelowZeroSec.store (0.0, std::memory_order_relaxed);
        chkBelow02Sec.store (0.0, std::memory_order_relaxed);
        chkMonoDropDb.store (0.0f, std::memory_order_relaxed);
        chkSideRatio.store (0.0f, std::memory_order_relaxed);
    }

    const int numCh = buffer.getNumChannels();
    const float* l = numCh > 0 ? buffer.getReadPointer (0) : nullptr;
    const float* r = numCh > 1 ? buffer.getReadPointer (1) : l;
    const double blockSr = sampleRate.load(); // tier A: un load por bloque (prepare no corre durante processBlock)

    // v0.84 opt CPU: visibilidad de la UI para este bloque. Lo que no esta
    // a la vista no se calcula (medidores por pestana, pushes a phase/
    // espectrograma, LUFS L/R, FIFO de analisis, LUFS vivo de la referencia).
    // El estereo de LUFS y el audio (referencia, monitor, ruteo) corren
    // siempre igual. Flanco de subida -> reset del medidor correspondiente.
    const int vizMaskNow = uiVizMask.load (std::memory_order_relaxed);
    const bool vizMeterOn = (vizMaskNow & kVizMeter) != 0;
    const bool vizPhaseOn = (vizMaskNow & kVizPhase) != 0;
    const bool vizVuOn = (vizMaskNow & kVizVu) != 0;
    const bool vizSpecOn = (vizMaskNow & kVizSpectrogram) != 0;
    const bool vizAnalysisOn = (vizMaskNow & (kVizSpectrum | kVizStereo)) != 0; // Stereo Image consume los mismos hops crudos
    const bool vizDrOn = vizMeterOn || vizSpecOn; // DR14 tambien se muestra en la sub-barra del espectrograma
    const bool editorVisibleOn = vizMaskNow != 0;
    const bool scopeOn = scopeCaptureOn.load (std::memory_order_relaxed) != 0; // tier B: anillo Masterscope solo a la vista
    const bool latCapOn = latencyCaptureOn.load (std::memory_order_relaxed) != 0; // tier B: captura de latencia armada
    if (vizMaskNow != prevUiVizMask)
    {
        const int rising = vizMaskNow & ~prevUiVizMask;
        if ((rising & kVizMeter) != 0)
            peakMeter.reset();
        const bool peakWasOn = (prevUiVizMask & (kVizMeter | kVizPhase | kVizVu)) != 0;
        if ((rising & (kVizPhase | kVizVu)) != 0 && ! peakWasOn)
            peakMeter.reset(); // Phase/VU tambien leen vizPeakL/R: sin esto arrancaria con envolvente vieja
        const bool drWasOn = (prevUiVizMask & (kVizMeter | kVizSpectrogram)) != 0;
        if ((rising & (kVizMeter | kVizSpectrogram)) != 0 && ! drWasOn)
        {
            dr.reset();
            drPowL.clear(); drPowR.clear(); drPkL.clear(); drPkR.clear();
            drAccL = drAccR = 0.0;
            drPkAccL = drPkAccR = 0.0f;
            drBlockN = 0;
            vizDrDb.store (-100.0f, std::memory_order_relaxed);
        }
        if ((rising & kVizPhase) != 0)
            phaseScope.reset();
        if ((rising & kVizVu) != 0)
        {
            vuPpm.reset();
            movingRms.reset();
        }
        if ((rising & kVizSpectrogram) != 0)
            specClearPending.store (true, std::memory_order_relaxed);
        if (editorVisibleOn && prevUiVizMask == 0)
        {
            // Reapertura del editor: LUFS por canal y LUFS vivo de B
            // arrancan frescos (sin el hueco cerrado); el estereo sigue
            // continuo siempre.
            const unsigned long srCh =
                (unsigned long) std::llround (juce::jmax (1.0, blockSr));
            if (loudnessStateL != nullptr)
            {
                ebur128_destroy (&loudnessStateL);
                loudnessStateL = ebur128_init (1, srCh, int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
            }
            if (loudnessStateR != nullptr)
            {
                ebur128_destroy (&loudnessStateR);
                loudnessStateR = ebur128_init (1, srCh, int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
            }
            meterLufsL.store (-120.0f, std::memory_order_relaxed);
            meterLufsR.store (-120.0f, std::memory_order_relaxed);
            refLoudnessOwner = nullptr;
            refLoudnessSamples = 0;
            refLoudGateSeen = false; refLoudnessQueryCounter = 0; // tier B
        }
        prevUiVizMask = vizMaskNow;
    }

    // ---- v0.43: DR aproximado (solo hilo de audio; con Meter o Espectrograma a la vista) ----
    if (l != nullptr && r != nullptr && vizDrOn)
    {
        const int blockLen = juce::jmax (1, (int) (getCurrentSampleRate() * 3.0));
        for (int i = 0; i < numSamples; ++i)
        {
            const float a = l[i], b = r[i];
            drAccL += (double) a * a;
            drAccR += (double) b * b;
            drPkAccL = juce::jmax (drPkAccL, std::abs (a));
            drPkAccR = juce::jmax (drPkAccR, std::abs (b));
            if (++drBlockN >= blockLen)
            {
                drPowL.push_back ((float) (drAccL / (double) drBlockN));
                drPowR.push_back ((float) (drAccR / (double) drBlockN));
                drPkL.push_back (drPkAccL);
                drPkR.push_back (drPkAccR);
                if (drPowL.size() > 1200)              // ~1 h de ventana
                {
                    drPowL.erase (drPowL.begin()); drPowR.erase (drPowR.begin());
                    drPkL.erase (drPkL.begin());   drPkR.erase (drPkR.begin());
                }
                vizDrDb.store (dr14Mix (drPowL, drPowR, drPkL, drPkR, drScratchPow, drScratchPk), std::memory_order_relaxed);
                drAccL = drAccR = 0.0;
                drPkAccL = drPkAccR = 0.0f;
                drBlockN = 0;
            }
        }
    }

    // ---- v0.42: pestanas de visualizacion (solo lectura de la entrada) ----
    // Corre solo el medidor de la pestana activa. Phase y espectrograma usan
    // try_lock: si la UI esta copiando, este bloque se salta sin bloquear audio.
    if (l != nullptr)
    {
        // v0.84 opt CPU: cada medidor corre solo con su pestana a la vista
        // (Peak tambien alimenta los LEDs Peak de Phase/VU). Al volver a la
        // vista el flanco de subida resetea el estado (ver arriba), asi que
        // no hay estado viejo ni huecos mezclados.
        if (vizMeterOn || vizPhaseOn || vizVuOn)
        {
            peakMeter.process (l, r, numSamples);
            const auto pm = peakMeter.getResult();
            vizPeakL.store (pm.peakL, std::memory_order_relaxed);
            vizPeakR.store (pm.peakR, std::memory_order_relaxed);
        }
        if (vizMeterOn)
        {
            dr.process (l, r, numSamples);
            vizRmsDb.store (dr.getResult().rmsLdb, std::memory_order_relaxed);
        }

        if (vizPhaseOn)
        {
            phaseScope.process (l, r, numSamples);
            vizCorr.store (phaseScope.getCorrelation(), std::memory_order_relaxed);
            pushPhaseInput (l, r != nullptr ? r : l, numSamples);
        }

        if (vizVuOn) // v0.84 opt CPU: toda la seccion VU (incl. pow del P-norm) solo a la vista
        {
        // v0.48: las calibraciones VU/PPM de Ajustes por fin alimentan al
        // medidor del panel (antes eran parametros muertos).
        vuPpm.setVUCalibration (param (ParamIDs::vuMeterVUCalibration));
        vuPpm.setPPMCalibration (param (ParamIDs::vuMeterPPMCalibration));
        // v0.59: detector elegible (default P-norm idx 3, ver Parameters.cpp).
        vuPpm.setDetectorMode (choice (ParamIDs::vuMeterDetector));
        // v0.84 (auditoria): setDetectorP hace 2 tgamma y los releases un exp()
        // por bloque; con cache por valor los coeficientes son IDENTICOS y
        // solo se recalculan cuando el parametro realmente cambia.
        const float detPNow = param (ParamIDs::vuMeterDetectorP);
        if (detPNow != detPCache) { detPCache = detPNow; vuPpm.setDetectorP (detPNow); }
        const float pkRelNow = param (ParamIDs::vuMeterPeakReleaseMs);
        if (pkRelNow != peakRelCache) { peakRelCache = pkRelNow; vuPpm.setPeakReleaseMs (pkRelNow); }
        const float valRelNow = param (ParamIDs::vuMeterValueReleaseMs);
        if (valRelNow != valueRelCache) { valueRelCache = valRelNow; vuPpm.setValueReleaseMs (valRelNow); }
        // v0.58: Meter Settings — tipo de medidor (preset PPM) y balistica
        // resuelta desde RISE/FALLBACK/OVERSHOOT segun VU-mode. Solo se
        // recalcula cuando cambia algun ajuste (cache).
        {
            const int specType = choice (ParamIDs::vuMeterType);
            if (specType != specCacheType)
            {
                specCacheType = specType;
                // Presets PPM aproximados por tipo (taus de envolvente ms +
                // offset de escala para que el seno de calibracion descanse
                // en 0 sobre la escala visible). La escala visible no cambia
                // entre tipos; ver la ayuda en SettingsPanel.
                switch (specType)
                {
                    case 1:  vuPpm.setPpmPreset (2.2f,  65.0f, -15.0f); break; // DIN
                    case 2:  vuPpm.setPpmPreset (2.2f, 260.0f, -15.0f); break; // BBC
                    case 3:  vuPpm.setPpmPreset (2.2f, 130.0f, -15.0f); break; // EBU
                    case 4:  vuPpm.setPpmPreset (2.2f, 195.0f, -15.0f); break; // Nordic
                    default: vuPpm.setPpmPreset (10.0f, 1500.0f, 0.0f); break; // VU/RMS: PPM generico
                }
            }

            const int   specVuMode = choice (ParamIDs::vuMeterVuMode);
            const float specRise   = param (ParamIDs::vuMeterRiseMs);
            const float specFall   = param (ParamIDs::vuMeterFallbackMs);
            const float specOs     = param (ParamIDs::vuMeterOvershootPct);

            if (specVuMode != specCacheVuMode || specRise != specCacheRise
                || specFall != specCacheFall || specOs != specCacheOs)
            {
                specCacheVuMode = specVuMode;
                specCacheRise = specRise;
                specCacheFall = specFall;
                specCacheOs = specOs;
                vuPpm.setSpecBallistics (specRise, specFall, specOs, specVuMode);
            }
        }
        // v0.78: senal de test interna SOLO para el panel VU (vuPpm +
        // movingRms). No toca la salida, el analisis ni el LUFS: el usuario
        // puede verificar la aguja (-18 dBFS RMS = 0 VU con la calibracion
        // de fabrica) sin hacer sonar nada.
        const float* vuInL = l;
        const float* vuInR = r;
        {
            const int testMode = choice (ParamIDs::vuTestMode);
            if (testMode > 0 && numSamples <= (int) vuTestL.size()
                && numSamples <= (int) vuTestR.size())
            {
                const double srT = juce::jmax (1.0, blockSr);
                const double freq = testMode == 3 ? 50.0 : 1000.0;
                const double inc = 2.0 * juce::MathConstants<double>::pi * freq / srT;
                const float amp = 0.17783f; // -18 dBFS RMS
                const unsigned long long burstLen = (unsigned long long) std::llround (srT * 0.1);
                const unsigned long long burstPeriod = (unsigned long long) std::llround (srT);
                if (burstPeriod > 0 && vuTestBurstPos >= burstPeriod)
                    vuTestBurstPos %= burstPeriod; // tier A: invariante < burstPeriod (prepare resetea al cambiar el SR)
                for (int i = 0; i < numSamples; ++i)
                {
                    vuTestPhase += inc;
                    if (vuTestPhase >= 2.0 * juce::MathConstants<double>::pi)
                        vuTestPhase -= 2.0 * juce::MathConstants<double>::pi;
                    bool on = true;
                    if (testMode == 2)
                        on = burstPeriod > 0 && (vuTestBurstPos % burstPeriod) < burstLen;
                    const float v = on ? amp * (float) std::sin (vuTestPhase) : 0.0f;
                    vuTestL[size_t (i)] = v;
                    vuTestR[size_t (i)] = v;
                    ++vuTestBurstPos;
                    if (burstPeriod > 0 && vuTestBurstPos >= burstPeriod)
                        vuTestBurstPos = 0;
                }
                vuInL = vuTestL.data();
                vuInR = vuTestR.data();
            }
        }
        vuPpm.setMode (vizVuMode.load (std::memory_order_relaxed) == 1);
        vuPpm.process (vuInL, vuInR, numSamples);
        const auto v = vuPpm.getResult();
        const float vals[8] = { v.vuL, v.vuR, v.vuM, v.vuS, v.ppmL, v.ppmR, v.ppmM, v.ppmS };
        for (int k = 0; k < 8; ++k)
        {
            // v0.51: trim por canal (sin tocar el piso de silencio)
            const float tr = vizVuTrim[k % 4].load (std::memory_order_relaxed);
            vizVu[k].store (vals[k] <= -99.0f ? vals[k] : vals[k] + tr, std::memory_order_relaxed);
        }

        // v0.66: pico dBFS del numero derecho (solo display, con trim en dB)
        {
            const float vvals[4] = { v.vuValL, v.vuValR, v.vuValM, v.vuValS };
            for (int k = 0; k < 4; ++k)
            {
                const float tr = vizVuTrim[k].load (std::memory_order_relaxed);
                vizVuVal[k].store (vvals[k] <= -99.0f ? vvals[k] : vvals[k] + tr, std::memory_order_relaxed);
            }
        }

        // v0.68: pico de bloque por canal (LEDs Peak/Clip de cada modulo)
        {
            const float pvals[4] = { v.blkPeakDbL, v.blkPeakDbR, v.blkPeakDbM, v.blkPeakDbS };
            for (int k = 0; k < 4; ++k)
                vizPeakDb[k].store (pvals[k], std::memory_order_relaxed);
        }

        // v0.53: hold de aguja en el hilo de audio. Captura el pico
        // intra-bloque (antes: muestreo UI a 30 Hz, perdia picos), retiene
        // 5.0 s y luego cae hacia el valor actual con tau=65.14 ms en dB.
        // v0.58: dos retenciones separadas de Meter Settings — la de la
        // AGUJA hold (Hold Needle) y la del valor de DISPLAY retenido —
        // cada una con su opcion inf (retencion infinita hasta reset).
        const double dtB = double (numSamples) / std::max (1.0, getCurrentSampleRate());
        const double needleRet = flag (ParamIDs::vuMeterHoldNeedleInf)
                                     ? 1.0e9 : double (param (ParamIDs::vuMeterHoldNeedleS));
        const double dispRet   = flag (ParamIDs::vuMeterDisplayHoldInf)
                                     ? 1.0e9 : double (param (ParamIDs::vuMeterDisplayHoldS));

        if (vizHoldReset.exchange (false, std::memory_order_relaxed))
            for (int k = 0; k < 12; ++k)
            {
                vuHoldInit[k] = false;
                vuDispInit[k] = false;
            }

        // v0.71: clic en el LED o en un numero digital = reiniciar la
        // medicion de ese modulo (holds VU/PPM/RMS + seguidor de pico)
        {
            const int rstCh = vizVuResetCh.exchange (-1, std::memory_order_relaxed);
            if (rstCh >= 0 && rstCh < 4)
            {
                vuHoldInit[rstCh] = vuDispInit[rstCh] = false;
                vuHoldInit[rstCh + 4] = vuDispInit[rstCh + 4] = false;
                vuHoldInit[rstCh + 8] = vuDispInit[rstCh + 8] = false;
                vuPpm.resetPeakChannel (rstCh);
            }
        }

        auto updHoldVals = [dtB] (bool& init, float& heldDb, double& age, float curDb, double retention)
        {
            if (! init || curDb > heldDb)
            {
                heldDb = curDb;
                age = 0.0;
                init = true;
            }
            else
            {
                age += dtB;

                if (age > retention)
                {
                    const double f = 1.0 - std::exp (-dtB / 0.065143);
                    heldDb = float (heldDb + f * (double (curDb) - double (heldDb)));
                }
            }
        };

        const float peakRaw[8] = { std::max (v.vuL, v.vuPeakL), std::max (v.vuR, v.vuPeakR),
                                   std::max (v.vuM, v.vuPeakM), std::max (v.vuS, v.vuPeakS),
                                   std::max (v.ppmL, v.ppmPeakL), std::max (v.ppmR, v.ppmPeakR),
                                   std::max (v.ppmM, v.ppmPeakM), std::max (v.ppmS, v.ppmPeakS) };

        for (int k = 0; k < 8; ++k)
        {
            updHoldVals (vuHoldInit[k], vuHoldDb[k], vuHoldAge[k], peakRaw[k], needleRet);
            updHoldVals (vuDispInit[k], vuDispDb[k], vuDispAge[k], peakRaw[k], dispRet);
            const float tr = vizVuTrim[k % 4].load (std::memory_order_relaxed);
            vizVuHeld[k].store (vuHoldDb[k] <= -99.0f ? vuHoldDb[k] : vuHoldDb[k] + tr,
                                std::memory_order_relaxed);
            vizVuDispHeld[k].store (vuDispDb[k] <= -99.0f ? vuDispDb[k] : vuDispDb[k] + tr,
                                    std::memory_order_relaxed);
        }

        // v0.45: RMS de ventana movil sobre L/R/M/S independientes.
        // Punto de medicion: la MISMA entrada pre-DSP que VU/PPM (este bloque
        // lee los punteros crudos antes del loop de mezcla). No es post-DSP:
        // asi los tres modos del panel son comparables entre si.
        const float rmsWinMs = param (ParamIDs::vuMeterRmsWindowMs);
        if (rmsWinMs != lastRmsWindowMs)
        {
            movingRms.setWindowMs (rmsWinMs);
            lastRmsWindowMs = rmsWinMs;
        }
        const float rmsSmMs = param (ParamIDs::vuMeterRmsSmoothingMs);
        if (rmsSmMs != lastRmsSmoothingMs)
        {
            movingRms.setSmoothingMs (rmsSmMs);
            lastRmsSmoothingMs = rmsSmMs;
        }
        movingRms.process (vuInL, vuInR, numSamples);
        {
            float rmsLin[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            movingRms.getRms (rmsLin);
            const float rmsRefDb = param (ParamIDs::vuMeterRmsCalibration); // dBFS RMS que lee 0
            for (int k = 0; k < 4; ++k)
            {
                float db = rmsLin[k] > 1.0e-12f
                               ? float (20.0 * std::log10 (double (rmsLin[k]))) - rmsRefDb
                               : -100.0f;
                db = std::max (-100.0f, db);

                updHoldVals (vuHoldInit[8 + k], vuHoldDb[8 + k], vuHoldAge[8 + k], db, needleRet);
                updHoldVals (vuDispInit[8 + k], vuDispDb[8 + k], vuDispAge[8 + k], db, dispRet);

                const float tr = vizVuTrim[k].load (std::memory_order_relaxed);

                // v0.53: publicar hold RMS con trim
                vizVuRmsHeld[k].store (vuHoldDb[8 + k] <= -99.0f ? vuHoldDb[8 + k]
                                                                 : vuHoldDb[8 + k] + tr,
                                       std::memory_order_relaxed);
                vizVuRmsDispHeld[k].store (vuDispDb[8 + k] <= -99.0f ? vuDispDb[8 + k]
                                                                     : vuDispDb[8 + k] + tr,
                                           std::memory_order_relaxed);

                if (db > -99.0f)
                    db += tr; // v0.51

                vizVuRms[k].store (db, std::memory_order_relaxed);
            }
        }
        } // fin seccion VU (v0.84 opt)
    }

    // Espectrograma: copia solo con su pestaña a la vista (v0.84 opt CPU).
    if (l != nullptr && vizSpecOn)
        pushSpectrogramInput (l, r != nullptr ? r : l, numSamples);

    // ---- Metering (audio thread) -----------------------------------------
    // Peak/RMS/width accumulators: folded into the reference mix loop below so
    // the input buffer is traversed once instead of twice (same per-sample
    // arithmetic in the same order — bit-identical values).
    float pk = 0, pkL = 0, pkR = 0;
    float mixBMin = 0.0f, mixBMax = 0.0f;
    double sq = 0, mid = 0, side = 0;
    double pL = 0, pR = 0, pLL = 0, pRR = 0, pLR = 0;   // Pearson sums (mix)
    // v0.21 Match %: acumuladores del lado de la referencia (solo
    // muestras de ref audibles; no tocan la salida).
    double refSq = 0, refMidE = 0, refSideE = 0, refPk = 0;
    double rL = 0, rR = 0, rLL = 0, rRR = 0, rLR = 0;   // Pearson sums (ref)
    int refN = 0;
    int refScratchFrames = 0;   // v0.23 fix: frames de ref para ebur128 vivo

    // True peak / LUFS metering. Tier B (#12): los acumuladores QC y la
    // alimentacion a ebur128 viven en la pasada principal de mezcla/ref
    // (mismos cortes de 512); el cierre y las queries van despues del loop.
    double blockTrue = 0;
    constexpr int chunkSize = 512;
    float interleaved[chunkSize * 2];
    float monoL[chunkSize], monoR[chunkSize]; // v0.78: LUFS por canal (estados mono)
    int qcChunkPos = 0; // tier B #12: posicion dentro del chunk de alimentacion
    const double measSr = juce::jmax (1.0, blockSr);
    // v0.24: la ganancia de A (mixGainDb) entra tambien en el analisis
    // (espectro, LUFS, peak/RMS/width), simetrico con refTrim en B, para
    // que el Match se vea igual de los dos lados. La salida no la re-aplica.
    const float aStreamGain = juce::Decibels::decibelsToGain (mixGainDbValue.load());


    // ---- Reference Track & Analysis FIFO ---------------------------------
    const juce::ScopedTryLock lock (refsLock);
    // v0.84 (glitches): si la UI tiene refsLock (Match/carga), antes este
    // bloque salteaba la referencia entera (cortes audibles en B/overlap).
    // Se sigue con la ultima activa cacheada por este hilo (shared_ptr:
    // el objeto queda vivo hasta que un lock exitoso la reemplace).
    if (lock.isLocked())
    {
        cachedActiveRef = active;
        cachedStemBuf = stemBufShared; // Fase 1a stems (null si no se usa)
        cachedPreviewBuf = previewBufShared; // v0.84 preview del Banco
    }
    else
        audioRefLockMisses.fetch_add (1, std::memory_order_relaxed);
    Reference* ref = cachedActiveRef ? cachedActiveRef.get() : nullptr;
    int length = ref ? ref->audio.getNumSamples() : 0;
    if (length < 2) ref = nullptr;

    const int mode = analysisChannel.load (std::memory_order_relaxed);
    const bool outputReference = audition.load() && ref;
    const bool overlapReference = refOverlapEnabled.load() && ref;
    const float overlapGain = refOverlapGain.load();
    const float bStreamGain = juce::Decibels::decibelsToGain (refStreamGainDbValue.load());
    const int monMode = monitorModeValue.load (std::memory_order_relaxed); // v0.84
    const int sampleTrim = refSampleOffsetValue.load();

    // v0.78: filtros de monitor HP/LP (SOLO escucha, despues del ruteo y del
    // mono). No entran en mediciones, analisis ni en la FIFO del editor.
    const bool monHpOn = flag (ParamIDs::monitorHpEnabled);
    const bool monLpOn = flag (ParamIDs::monitorLpEnabled);
    const bool monBpOn = flag (ParamIDs::monitorBpEnabled); // v0.83
    int monHpSec = 1, monLpSec = 1, monBpSec = 2; // v0.83: secciones en cascada segun pendiente
    bool monLinPhase = false; // v0.84: fase lineal FIR en la salida de escucha (post-loop)
    if (monHpOn || monLpOn || monBpOn)
    {
        const double monSr = juce::jmax (1.0, blockSr);
        const int slopeIdx = juce::jlimit (0, 7, int (param (ParamIDs::monitorSlope) + 0.5f)); // v0.84: 12..96 dB/oct (via cache v0.84 opt)
        monLinPhase = int (param (ParamIDs::monitorPhase) + 0.5f) >= 1; // v0.84
        monHpSec = slopeIdx + 1;
        monLpSec = slopeIdx + 1;
        monBpSec = 2 * (slopeIdx + 1);
        const bool slopeChanged = slopeIdx != monCacheSlopeKey;
        if (slopeChanged)
            monCacheSlopeKey = slopeIdx;

        // v0.83: la Q del parametro es la Q MOSTRADA; 1.0 = Butterworth real
        // (maximamente plano, sin pico en el corte). El biquad RBJ usa la
        // interna = mostrada * 0.7071. Antes Q=1.0 interna metia ~+1.5 dB de
        // pico junto al corte, que se veia como una curva rara.
        if (monHpOn)
        {
            const float f = param (ParamIDs::monitorHpFreq);
            const float qd = param (ParamIDs::monitorHpQ);
            if (f != monCacheHpKey || qd != monCacheHpQKey || slopeChanged)
            {
                monCacheHpKey = f;
                monCacheHpQKey = qd;
                const Biquad proto = Biquad::highPass (f, float (monSr), qd * 0.70710678f);
                for (int sec = 0; sec < monHpSec; ++sec)
                {
                    monitorFilters[size_t (0 + sec * 2 + 0)] = proto;
                    monitorFilters[size_t (0 + sec * 2 + 1)] = proto;
                }
            }
        }
        else if (monCacheHpKey != -2.0f)
        {
            monCacheHpKey = -2.0f;
        }
        if (monLpOn)
        {
            const float f = param (ParamIDs::monitorLpFreq);
            const float qd = param (ParamIDs::monitorLpQ);
            if (f != monCacheLpKey || qd != monCacheLpQKey || slopeChanged)
            {
                monCacheLpKey = f;
                monCacheLpQKey = qd;
                const Biquad proto = Biquad::lowPass (f, float (monSr), qd * 0.70710678f);
                for (int sec = 0; sec < monLpSec; ++sec)
                {
                    monitorFilters[size_t (16 + sec * 2 + 0)] = proto; // v0.84: LP arranca en 16
                    monitorFilters[size_t (16 + sec * 2 + 1)] = proto;
                }
            }
        }
        else if (monCacheLpKey != -2.0f)
        {
            monCacheLpKey = -2.0f;
        }
        if (monBpOn)
        {
            const float f = param (ParamIDs::monitorBpFreq);
            const float qd = param (ParamIDs::monitorBpQ);
            if (f != monCacheBpKey || qd != monCacheBpQKey || slopeChanged)
            {
                monCacheBpKey = f;
                monCacheBpQKey = qd;
                const Biquad proto = Biquad::bandPass (f, qd * 0.70710678f, float (monSr));
                for (int sec = 0; sec < monBpSec; ++sec)
                {
                    monitorFilters[size_t (32 + sec * 2 + 0)] = proto; // v0.84: BP arranca en 32
                    monitorFilters[size_t (32 + sec * 2 + 1)] = proto;
                }
            }
        }
        else if (monCacheBpKey != -2.0f)
        {
            monCacheBpKey = -2.0f;
        }

        if (monLinPhase) // v0.84: coeficientes FIR (escucha); throttle 40 ms al arrastrar nodos
        {
            const auto nowMs = juce::Time::getMillisecondCounter();
            if (nowMs - monFirLastBuildMs >= 40)
            {
                monFirLastBuildMs = nowMs;
                const int taps = firTapsForSlope (slopeIdx);
                const bool slopeOrPhaseChanged = slopeIdx != monFirSlopeKey || monFirPhaseKey != monLinPhase;
                auto setCoeffs = [] (juce::dsp::FIR::Filter<float>* firs, const std::vector<float>& c)
                {
                    auto ptr = juce::dsp::FIR::Coefficients<float>::Ptr (
                        new juce::dsp::FIR::Coefficients<float> (c.data(), c.size()));
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        firs[ch].coefficients = ptr;
                        firs[ch].reset();
                    }
                };
                if (monHpOn)
                {
                    const float f = param (ParamIDs::monitorHpFreq);
                    const float qd = param (ParamIDs::monitorHpQ);
                    if (f != monFirHpKey || qd != monFirHpQKey || slopeOrPhaseChanged)
                    {
                        monFirHpKey = f; monFirHpQKey = qd;
                        setCoeffs (monFirHp, makeFirHighPassCoeffs (monSr, f, taps));
                    }
                }
                if (monLpOn)
                {
                    const float f = param (ParamIDs::monitorLpFreq);
                    const float qd = param (ParamIDs::monitorLpQ);
                    if (f != monFirLpKey || qd != monFirLpQKey || slopeOrPhaseChanged)
                    {
                        monFirLpKey = f; monFirLpQKey = qd;
                        setCoeffs (monFirLp, makeFirLowPassRaw (monSr, f, taps, true));
                    }
                }
                if (monBpOn)
                {
                    const float fc = param (ParamIDs::monitorBpFreq);
                    const float qd = param (ParamIDs::monitorBpQ);
                    if (fc != monFirBpKey || qd != monFirBpQKey || slopeOrPhaseChanged)
                    {
                        monFirBpKey = fc; monFirBpQKey = qd;
                        const float bw = fc / juce::jmax (0.05f, qd);
                        const float lo = juce::jmax (5.0f, fc - 0.5f * bw);
                        const float hi = juce::jmin (float (monSr * 0.49), fc + 0.5f * bw);
                        setCoeffs (monFirBp, makeFirBandPassCoeffs (monSr, lo, hi, fc, taps));
                    }
                }
                monFirSlopeKey = slopeIdx;
                monFirPhaseKey = monLinPhase;
            }
        }
    }

    // The reference transport is confined to the selected region. Loop wraps
    // inside it; without loop it stops at the end. Sync follows the host with
    // a user offset, which is how the A/B overlap stays aligned to the mix.
    const double refDuration = ref ? ref->durationSec() : 0.0;
    double regionStart = ref ? refRegionStartSec.load() : 0.0;
    double regionEnd = ref ? refRegionEndSec.load() : 0.0;
    if (regionEnd <= regionStart)
    {
        regionStart = 0.0;
        regionEnd = refDuration;
    }
    regionStart = juce::jlimit (0.0, refDuration, regionStart);
    regionEnd = juce::jlimit (regionStart, refDuration, regionEnd);

    bool loopEnabled = refLoopEnabled.load();
    bool refPlayingNow = refPlaying.load();
    const auto playbackMode = static_cast<RefPlaybackMode> (refPlaybackMode.load());
    const bool syncMode = playbackMode == RefPlaybackMode::Sync;
    const bool latchMode = playbackMode == RefPlaybackMode::Latch;
    const double syncOffset = refSyncOffsetSec.load();
    const double srRef = ref ? ref->sampleRate : 44100.0;
    const double pluginSr = blockSr;
    // v0.23 fix: si hay re-muestreo, la tabla sinc debe estar construida.
    // Normalmente se arma en prepareToPlay/carga (hilo de mensaje); aqui
    // solo queda la red de seguridad si cambio un SR por otro camino.
    if (ref != nullptr && std::abs (srRef - pluginSr) > 1.0e-6
        && (resampleTableSrIn != srRef || resampleTableSrOut != pluginSr))
        rebuildResampleTable (srRef, pluginSr);

    // v0.23 fix: estado ebur128 propio de la referencia. Se (re)crea cuando
    // cambia el archivo cargado; prepareToPlay/dtor lo destruyen. Se alimenta
    // con las mismas muestras rl/rr del stream B.
    if (lock.isLocked() && ref != refLoudnessOwner)
    {
        if (refLoudnessState)
            ebur128_destroy (&refLoudnessState);
        refLoudnessOwner = ref;
        refLoudnessChannels = ref ? juce::jlimit (1, 2, ref->audio.getNumChannels()) : 0;
        refLoudnessSamples = 0;
        refLoudGateSeen = false; refLoudnessQueryCounter = 0; // tier B
        refLufsIntegratedLive.store (-120.0f, std::memory_order_relaxed);
        refTruePeakLiveDb.store (-120.0f, std::memory_order_relaxed); // v0.84: TP vivo se reinicia con la referencia
        if (ref != nullptr && refLoudnessChannels > 0)
            refLoudnessState = ebur128_init (unsigned (refLoudnessChannels),
                                             (unsigned long) std::llround (pluginSr),
                                             int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM | EBUR128_MODE_TRUE_PEAK)); // v0.84: + true peak vivo de B
    }
    if (refLoudnessState != nullptr && int (refLoudScratch.size()) < numSamples * 2)
        refLoudScratch.resize (size_t (numSamples * 2));
    const float refTrim = juce::Decibels::decibelsToGain (refGainDb.load()) * bStreamGain;

    double hostSec = -1.0;
    bool hasPlayHead = false;
    bool hostPlaying = false;

    if (ref)
    {
        if (auto* ph = getPlayHead())
        {
            if (auto position = ph->getPosition())
            {
                hasPlayHead = true;
                hostPlaying = position->getIsPlaying();

                if (auto t = position->getTimeInSeconds())
                {
                    if (*t >= 0.0)
                    {
                        // The UI "Set" button can grab the playhead in any
                        // playback mode, even when the host is parked.
                        lastHostTimeSec.store (*t);

                        if (hostPlaying)
                            hostSec = *t;
                    }
                }

                if (auto hostBpm = position->getBpm())
                    if (*hostBpm > 1.0)
                        hostBpmValue.store (*hostBpm);

                if (auto ts = position->getTimeSignature())
                {
                    if (ts->numerator >= 1 && ts->numerator <= 64)
                        hostTimeSigNum.store (ts->numerator);
                    if (ts->denominator >= 1 && ts->denominator <= 32)
                        hostTimeSigDenom.store (ts->denominator);
                }
            }
        }
    }

    if (syncMode)
    {
        // Sync maps host time to reference time. If the host is parked the
        // reference holds the current comparison point instead of drifting.
        refPlayingNow = hostSec >= 0.0;
    }
    else if (latchMode && hasPlayHead)
    {
        // Latch follows the host transport state but keeps its own playhead.
        refPlayingNow = hostPlaying;
    }

    if (! syncMode && ! latchMode && hasPlayHead)
    {
        // Follow the DAW transport: when the host pauses, the internal
        // reference audio pauses too; when it plays again the reference resumes
        // unless the user took over the transport in the meantime.
        if (! lastHostTransportKnown)
        {
            lastHostTransportKnown = true;
            lastHostPlaying = hostPlaying;

            if (! hostPlaying && refPlayingNow)
            {
                refPlayingNow = false;
                refPlaying.store (false);
                refAutoPausedByHost.store (true);
            }
        }
        else if (hostPlaying != lastHostPlaying)
        {
            lastHostPlaying = hostPlaying;

            if (! hostPlaying)
            {
                if (refPlayingNow)
                {
                    refPlayingNow = false;
                    refPlaying.store (false);
                    refAutoPausedByHost.store (true);
                }
            }
            else if (refAutoPausedByHost.load())
            {
                refPlayingNow = true;
                refPlaying.store (true);
                refAutoPausedByHost.store (false);
            }
        }
    }

    if (ref)
    {
        const double seek = refSeekSec.exchange (-1.0);
        if (seek >= 0.0)
            refPosition = seek * srRef;
    }

    bool naturalStop = false;
    const bool useHostPosition = syncMode && hostSec >= 0.0;

    int start1, len1, start2, len2;
    fifo.prepareToWrite (numSamples, start1, len1, start2, len2);

    // Loop-invariant region bounds: computed once per block instead of every
    // sample (identical values: regionStart/End are the locals set above).
    int regionFirst = 0;
    int regionLast = 0;
    if (ref)
    {
        regionFirst = int (regionStart * srRef);
        regionLast = int (regionEnd * srRef);
        regionFirst = juce::jlimit (0, length - 1, regionFirst);
        regionLast = juce::jlimit (regionFirst + 1, length, regionLast);
    }
    const double regionSpanSec = regionEnd - regionStart;
    const unsigned scopeBase = scopePos.load (std::memory_order_relaxed);

    // v0.84 opt (resultado identico): punteros de canal de la referencia,
    // flags de re-muestreo/tabla, modo de audicion por banda y punteros de
    // salida resueltos una vez por bloque. Antes: getNumChannels/getSample
    // por tap del kernel, load+exchange atomicos por muestra (audicion) y
    // setSample por muestra en la salida.
    const float* refCh0 = nullptr;
    const float* refCh1 = nullptr;
    const bool refSrcResample = ref && std::abs (srRef - pluginSr) > 1.0e-6;
    const bool refTableReady = ! resampleTable.empty();
    if (ref)
    {
        refCh0 = ref->audio.getReadPointer (0);
        refCh1 = ref->audio.getNumChannels() > 1 ? ref->audio.getReadPointer (1) : refCh0;

        // Fase 1a stems: la mezcla de stems (mismo largo que la referencia)
        // reemplaza la fuente del render de B solo cuando la audicion de
        // stems esta activa. Inactiva por defecto: ningun valor cambia.
        if (stemAuditionOn.load (std::memory_order_relaxed) && cachedStemBuf != nullptr
            && cachedStemBuf->getNumSamples() == ref->audio.getNumSamples())
        {
            refCh0 = cachedStemBuf->getReadPointer (0);
            refCh1 = cachedStemBuf->getNumChannels() > 1 ? cachedStemBuf->getReadPointer (1) : refCh0;
        }
    }
    const int regionSpan0 = regionLast - regionFirst;
    const int trimWrapped = (sampleTrim != 0 && regionSpan0 > 0)
        ? ((sampleTrim % regionSpan0) + regionSpan0) % regionSpan0 : 0; // tier A: una division por bloque (antes una por muestra)
    const int bandMode = bandAuditionModeValue.load();
    if (bandMode != 0 && bandAuditionDirty.exchange (false))
        rebuildBandAuditionFilters (pluginSr);
    float* outCh0 = numCh > 0 ? buffer.getWritePointer (0) : nullptr;
    float* outCh1 = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
    for (int i = 0; i < numSamples; ++i)
    {
        float lv = l[i] * aStreamGain;
        float rv = r[i] * aStreamGain;
        // Tier B (#12): acumuladores QC/medicion + alimentacion ebur128 en los
        // mismos cortes de 512 del antiguo loop por chunks (mismo orden).
        interleaved[qcChunkPos * loudnessChannels] = lv;
        if (loudnessChannels > 1)
            interleaved[qcChunkPos * 2 + 1] = rv;
        if (editorVisibleOn) // v0.84 opt: LUFS por canal solo a la vista
        {
            monoL[qcChunkPos] = lv;
            monoR[qcChunkPos] = rv;
        }
        ++measSamples;
        measSqL += double (lv) * double (lv);
        measSqR += double (rv) * double (rv);
        measSumL += double (lv);
        measSumR += double (rv);
        measPeakL = juce::jmax (measPeakL, std::fabs (lv));
        measPeakR = juce::jmax (measPeakR, std::fabs (rv));
        {
            const float aMax = juce::jmax (std::fabs (lv), std::fabs (rv));
            if (aMax < 1.0e-4f)
            {
                ++silenceRunSamples;
                if (silenceRunSamples > longestSilenceSamples)
                    longestSilenceSamples = silenceRunSamples;
                if (! silenceCounted && silenceRunSamples >= (unsigned long long) std::ceil (measSr))
                {
                    silenceCounted = true;
                    ++silenceGapCount;
                }
            }
            else
            {
                silenceRunSamples = 0;
                silenceCounted = false;
            }
        }
        if (measSamples > 2)
        {
            auto updClick = [&] (float cur, float& p1, float& p2, int& cnt)
            {
                const float a1 = std::fabs (p1);
                if (a1 > 0.30f && std::fabs (p2) < 0.30f * a1 && std::fabs (cur) < 0.30f * a1
                    && std::fabs (p2) < 0.08f && std::fabs (cur) < 0.08f)
                {
                    ++cnt;
                    clickMaxLin = juce::jmax (clickMaxLin, a1);
                    lastClickSec = double (measSamples - 2) / measSr;
                }
                p2 = p1;
                p1 = cur;
            };
            updClick (lv, detPrev1L, detPrev2L, clickCountL);
            updClick (rv, detPrev1R, detPrev2R, clickCountR);
        }
        else
        {
            detPrev2L = detPrev1L; detPrev1L = lv;
            detPrev2R = detPrev1R; detPrev1R = rv;
        }
        {
            double power = (double (lv) * lv + double (rv) * rv) * 0.5;
            if (! rmsHistory.empty())
            {
                rmsSum -= rmsHistory[rmsIndex];
                rmsHistory[rmsIndex] = float (power);
                rmsSum += rmsHistory[rmsIndex];
                if (++rmsIndex >= rmsHistory.size()) rmsIndex = 0; // tier A: rmsIndex < size siempre
                rmsCount = std::min (rmsCount + 1, rmsHistory.size());
            }
        }
        if (++qcChunkPos == chunkSize || i == numSamples - 1)
        {
            if (loudnessState
                && ebur128_add_frames_float (loudnessState, interleaved, size_t (qcChunkPos)) == EBUR128_SUCCESS)
            {
                for (unsigned c = 0; c < unsigned (loudnessChannels); ++c)
                {
                    double v = 0;
                    if (ebur128_prev_true_peak (loudnessState, c, &v) == EBUR128_SUCCESS)
                        blockTrue = std::max (blockTrue, v);
                }
            }
            if (loudnessStateL && editorVisibleOn)
                ebur128_add_frames_float (loudnessStateL, monoL, size_t (qcChunkPos));
            if (loudnessStateR && editorVisibleOn)
                ebur128_add_frames_float (loudnessStateR, monoR, size_t (qcChunkPos));
            qcChunkPos = 0;
        }
        // Metering accumulators (former separate pass over the buffer).
        pk = std::max (pk, std::max (std::abs (lv), std::abs (rv)));
        pkL = std::max (pkL, std::abs (lv));
        pkR = std::max (pkR, std::abs (rv));
        if (l[i] < mixBMin) mixBMin = l[i];
        if (l[i] > mixBMax) mixBMax = l[i];
        if (r[i] < mixBMin) mixBMin = r[i];
        if (r[i] > mixBMax) mixBMax = r[i];
        sq += (double (lv) * lv + double (rv) * rv) * 0.5;
        mid += (lv + rv) * (lv + rv);
        side += (lv - rv) * (lv - rv);
        pL += lv; pR += rv; pLL += double (lv) * lv; pRR += double (rv) * rv;
        pLR += double (lv) * rv;
        float rl = 0, rr = 0;

        if (ref)
        {
            // regionFirst/regionLast were hoisted above the sample loop.

            bool muted = false;

            if (useHostPosition)
            {
                double target = hostSec + double (i) / pluginSr - syncOffset;
                const double span = regionSpanSec;

                if (loopEnabled && span > 1.0e-6)
                {
                    target = regionStart + std::fmod (target - regionStart, span);
                    if (target < regionStart)
                        target += span;
                }
                else if (target < regionStart || target >= regionEnd)
                {
                    target = regionStart;
                    muted = true;
                }

                refPosition = target * srRef;
            }

            int pos = int (refPosition);
            if (refPlayingNow && (pos < regionFirst || pos >= regionLast)) // tier A: sin play, fetchPos no se usa (rl/rr quedan 0)
            {
                if (loopEnabled || useHostPosition)
                {
                    const int span = regionLast - regionFirst;
                    pos = regionFirst + int (std::fmod (double (pos - regionFirst), double (span)));
                    if (pos < regionFirst)
                        pos += span;
                }
                else
                {
                    pos = juce::jlimit (regionFirst, regionLast - 1, pos);
                }
            }

            // A+B sample trim (Metric AB PDC): read the reference slightly
            // earlier or later without moving its playhead.
            int fetchPos = pos;
            if (trimWrapped != 0)
            {
                int relative = pos - regionFirst + trimWrapped;
                if (relative >= regionSpan0)
                    relative -= regionSpan0;
                fetchPos = regionFirst + relative;
            }

            // v0.23: mismo SR = lectura literal de la muestra. v0.84 opt:
            // sin re-muestreo la fraccion es 0 por definicion (se saltea el
            // floor por muestra) y la fila de pesos se hoisting por bloque
            // de salida (una sola vez para L y R).
            float frac = 0.0f;
            const float* resW = nullptr;
            if (refPlayingNow && refSrcResample)
            {
                frac = float (refPosition - std::floor (refPosition));
                if (frac < 0.0f || frac >= 1.0f)
                    frac = 0.0f;
                if (refTableReady)
                {
                    int q = int (frac * float (kResPhases));
                    if (q < 0) q = 0;
                    if (q >= kResPhases) q = kResPhases - 1;
                    resW = resampleTable.data() + size_t (q) * size_t (kResTaps);
                }
            }

            if (! muted && refPlayingNow)
            {
                float sL = 0.0f, sR = 0.0f;
                if (resW == nullptr)
                {
                    sL = refCh0[fetchPos];
                    sR = refCh1[fetchPos];
                }
                else if (refCh1 == refCh0)
                {
                    // Tier A: referencia mono — una sola convolucion, mismos taps y orden de suma.
                    const int half = kResTaps / 2;
                    double acc = 0.0;
                    if (regionSpan0 > 2 * half && fetchPos - half >= regionFirst && fetchPos + half < regionLast)
                    {
                        const float* p = refCh0 + fetchPos - half;
                        for (int j = 0; j < kResTaps; ++j)
                            acc += double (resW[j]) * double (p[j]);
                    }
                    else if (regionSpan0 > 2 * half)
                    {
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            int m = fetchPos + (j - half);
                            if (m < regionFirst) m += regionSpan0;
                            else if (m >= regionLast) m -= regionSpan0;
                            acc += double (resW[j]) * double (refCh0[m]);
                        }
                    }
                    else if (regionSpan0 > 0)
                    {
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            int m = fetchPos + (j - half);
                            int rel = (m - regionFirst) % regionSpan0;
                            if (rel < 0) rel += regionSpan0;
                            acc += double (resW[j]) * double (refCh0[regionFirst + rel]);
                        }
                    }
                    else
                    {
                        const int hi = juce::jmax (regionFirst, regionLast - 1);
                        for (int j = 0; j < kResTaps; ++j)
                            acc += double (resW[j]) * double (refCh0[juce::jlimit (regionFirst, hi, fetchPos + (j - half))]);
                    }
                    sL = sR = float (acc);
                }
                else
                {
                    // Tier A: un solo loop de taps con dos acumuladores; cada canal
                    // suma en el mismo orden de taps que antes.
                    const int half = kResTaps / 2;
                    double accL = 0.0, accR = 0.0;
                    if (regionSpan0 > 2 * half && fetchPos - half >= regionFirst && fetchPos + half < regionLast)
                    {
                        const float* pL = refCh0 + fetchPos - half;
                        const float* pR = refCh1 + fetchPos - half;
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            const double w = double (resW[j]);
                            accL += w * double (pL[j]);
                            accR += w * double (pR[j]);
                        }
                    }
                    else if (regionSpan0 > 2 * half)
                    {
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            int m = fetchPos + (j - half);
                            if (m < regionFirst) m += regionSpan0;
                            else if (m >= regionLast) m -= regionSpan0;
                            const double w = double (resW[j]);
                            accL += w * double (refCh0[m]);
                            accR += w * double (refCh1[m]);
                        }
                    }
                    else if (regionSpan0 > 0)
                    {
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            int m = fetchPos + (j - half);
                            int rel = (m - regionFirst) % regionSpan0;
                            if (rel < 0) rel += regionSpan0;
                            const int idx = regionFirst + rel;
                            const double w = double (resW[j]);
                            accL += w * double (refCh0[idx]);
                            accR += w * double (refCh1[idx]);
                        }
                    }
                    else
                    {
                        const int hi = juce::jmax (regionFirst, regionLast - 1);
                        for (int j = 0; j < kResTaps; ++j)
                        {
                            const int idx = juce::jlimit (regionFirst, hi, fetchPos + (j - half));
                            const double w = double (resW[j]);
                            accL += w * double (refCh0[idx]);
                            accR += w * double (refCh1[idx]);
                        }
                    }
                    sL = float (accL);
                    sR = float (accR);
                }
                rl = sL * refTrim;
                rr = sR * refTrim;
                // v0.21 Match %: mismas formulas de ancho/crest que el
                // lado de la mezcla (mid/side sobre rl, rr).
                refPk = std::max (refPk, double (std::max (std::abs (rl), std::abs (rr))));
                // v0.27 fix: misma convencion que sq del mix (media, no suma)
                // para que el RMS/crest de la ref sea comparable con el de A.
                // Antes refSq acumulaba L^2+R^2 y el RMS de B leia +3.01 dB
                // de mas: din se clavaba en 50 aunque la dinamica coincidiera.
                refSq += (double (rl) * rl + double (rr) * rr) * 0.5;
                refMidE += double (rl + rr) * (rl + rr);
                refSideE += double (rl - rr) * (rl - rr);
                rL += rl; rR += rr; rLL += double (rl) * rl; rRR += double (rr) * rr;
                rLR += double (rl) * rr;
                ++refN;
                // v0.22 Masterscope: ventana mono de la referencia.
                if (scopeOn) // tier B: sin osciloscopio a la vista no se escribe el anillo
                    scopeRefData[size_t ((scopeBase + (unsigned) i) & kScopeMask)]
                        .store (0.5f * (rl + rr), std::memory_order_relaxed);
                // v0.23 fix: alimenta el ebur128 de la referencia con estas
                // mismas muestras (stream B) para el LUFS vivo.
                if (refLoudnessState != nullptr && editorVisibleOn) // v0.84 opt: LUFS vivo de B solo a la vista
                {
                    if (refLoudnessChannels == 1)
                        refLoudScratch[size_t (refScratchFrames)] = rl;
                    else
                    {
                        refLoudScratch[size_t (refScratchFrames * 2)] = rl;
                        refLoudScratch[size_t (refScratchFrames * 2 + 1)] = rr;
                    }
                    ++refScratchFrames;
                }
            }

            if (latCapOn && i < int (latencyBlockMix.size())) // tier B: captura armada solo con editor visible
            {
                latencyBlockMix[size_t (i)] = 0.5f * (lv + rv);
                latencyBlockRef[size_t (i)] = 0.5f * (rl + rr);
            }
            // v0.22 Masterscope: ventana mono de la mezcla.
            if (scopeOn) // tier B: sin osciloscopio a la vista no se escribe el anillo
                scopeMixData[size_t ((scopeBase + (unsigned) i) & kScopeMask)]
                    .store (0.5f * (lv + rv), std::memory_order_relaxed);

            if (! useHostPosition && refPlayingNow)
            {
                refPosition += srRef / pluginSr;

                if (refPosition >= double (regionLast))
                {
                    if (loopEnabled)
                    {
                        const double span = double (regionLast - regionFirst);
                        refPosition = double (regionFirst)
                                    + std::fmod (refPosition - double (regionLast), span);
                    }
                    else
                    {
                        refPosition = double (regionLast) - 1.0;
                        refPlayingNow = false;
                        naturalStop = true;
                    }
                }
            }
        }

        if (vizAnalysisOn && i < len1 + len2) // v0.84 opt: sin Spectrum a la vista no se escribe la FIFO
        {
            int idx = i < len1 ? start1 + i : start2 + i - len1;
            auto choose = [mode] (float x, float y)
            {
                // v0.32 fix: el modo 3 de la UI es "Estéreo (potencia L/R)"
                // (main=L, second=R via fifoDataRight), no Mid. Devolver
                // 0.5*(x+y) mostraba Mono bajo la etiqueta Estéreo.
                return mode == 1 ? x
                     : mode == 2 ? y
                     : mode == 3 ? x
                     : mode == 4 ? 0.5f * (x - y)
                                 : 0.5f * (x + y); // default Mono (L+R)/2
            };

            auto k = size_t (idx);
            fifoMode[k] = static_cast<unsigned char> (mode);
            fifoData[k]       = choose (lv, rv);
            if (mode == 3) fifoDataRight[k] = rv; // Tier A: modo != 3 no duplica; popFFT rellena desde fifoData
            fifoRawLeft[k]    = lv;
            fifoRawRight[k]   = rv;
            fifoRef[k]        = choose (rl, rr);
            if (mode == 3) fifoRefRight[k] = rr; // Tier A: idem (popFFT rellena desde fifoRef)
            fifoRawRefLeft[k]  = rl;
            fifoRawRefRight[k] = rr;
        }

        // Band audition: filter both streams with the same band-pass so the
        // analysis FIFO above stays untouched. Isolate keeps the normal A/B
        // routing; difference always renders filtered A minus filtered B.
        float mixL = lv, mixR = rv, refL = rl, refR = rr; // bandMode hoisted pre-loop (v0.84 opt)
        if (bandMode != 0)
        {
            mixL = bandAuditionFilters[1].process (bandAuditionFilters[0].process (lv));
            mixR = bandAuditionFilters[3].process (bandAuditionFilters[2].process (rv));
            refL = bandAuditionFilters[5].process (bandAuditionFilters[4].process (rl));
            refR = bandAuditionFilters[7].process (bandAuditionFilters[6].process (rr));
        }

        float outL, outR;
        if (bandMode == 2)
        {
            // Difference: filtered mix minus the aligned filtered reference.
            outL = mixL - refL;
            outR = mixR - refR;
        }
        else if (outputReference)
        {
            outL = bandMode == 1 ? refL : rl;
            outR = bandMode == 1 ? refR : rr;
        }
        else if (overlapReference)
        {
            // A+B stream: mix keeps its fader and the reference is blended in.
            const float ml = bandMode == 1 ? mixL : lv;
            const float mr = bandMode == 1 ? mixR : rv;
            const float bl = bandMode == 1 ? refL : rl;
            const float br = bandMode == 1 ? refR : rr;
            outL = ml + bl * overlapGain;
            outR = mr + br * overlapGain;
        }
        else
        {
            const float ml = bandMode == 1 ? mixL : lv;
            const float mr = bandMode == 1 ? mixR : rv;
            outL = ml;
            outR = mr;
        }

        // v0.84: Mid/Side tambien mandan en el audio (desde el canal).
        if (monMode == 1)
        {
            const float mid = 0.5f * (outL + outR);
            outL = outR = mid;
        }
        else if (monMode == 2)
        {
            const float side = 0.5f * (outL - outR);
            outL = side;
            outR = -side;
        }
        else if (monMode == 3)
        {
            // v0.84: Side mono ESTILO Metric AB (verificado: correlacion +1
            // y nivel): (L-R)/2 plegado a ambos canales, igual que el Mid
            // (L+R)/2. La version sin dividir sonaba +6.02 dB de mas que
            // Metric AB (medido por el usuario): el factor 2 sobraba.
            const float sideMono = 0.5f * (outL - outR);
            outL = outR = sideMono;
        }
        else if (monMode == 4)
        {
            outR = 0.0f; // v0.84: solo L in-place (S + L): solo el auricular izquierdo
        }
        else if (monMode == 5)
        {
            outL = 0.0f; // v0.84: solo R in-place (S + R): solo el auricular derecho
        }
        else if (monMode == 6)
        {
            const float onlyL = outL; // L sin S: solo el canal izquierdo, plegado a mono
            outL = outR = onlyL;
        }
        else if (monMode == 7)
        {
            const float onlyR = outR; // R sin S: solo el canal derecho, plegado a mono
            outL = outR = onlyR;
        }

        if (monHpOn && ! monLinPhase) // v0.84: en lineal va el FIR post-loop
        {
            for (int sec = 0; sec < monHpSec; ++sec)
            {
                outL = monitorFilters[size_t (0 + sec * 2 + 0)].process (outL);
                outR = monitorFilters[size_t (0 + sec * 2 + 1)].process (outR);
            }
        }
        if (monLpOn && ! monLinPhase) // v0.84
        {
            for (int sec = 0; sec < monLpSec; ++sec)
            {
                outL = monitorFilters[size_t (16 + sec * 2 + 0)].process (outL);
                outR = monitorFilters[size_t (16 + sec * 2 + 1)].process (outR);
            }
        }
        if (monBpOn && ! monLinPhase) // v0.83, v0.84: lineal por FIR
        {
            for (int sec = 0; sec < monBpSec; ++sec)
            {
                outL = monitorFilters[size_t (32 + sec * 2 + 0)].process (outL);
                outR = monitorFilters[size_t (32 + sec * 2 + 1)].process (outR);
            }
        }

        if (outCh0 != nullptr) outCh0[i] = outL;
        if (outCh1 != nullptr) outCh1[i] = outR;
    }

    if (monLinPhase) // v0.84: fase lineal de escucha (FIR por bloque; no toca mediciones ni la FIFO, solo la salida)
    {
        auto block = juce::dsp::AudioBlock<float> (buffer);
        auto runFirs = [&block] (juce::dsp::FIR::Filter<float>* firs)
        {
            const int nch = juce::jmin (2, int (block.getNumChannels()));
            for (int ch = 0; ch < nch; ++ch)
            {
                auto chBlock = block.getSingleChannelBlock (size_t (ch));
                juce::dsp::ProcessContextReplacing<float> ctx (chBlock);
                firs[ch].process (ctx);
            }
        };
        if (monHpOn) runFirs (monFirHp);
        if (monLpOn) runFirs (monFirLp);
        if (monBpOn) runFirs (monFirBp);
    }

    // Tier B (#12): cierre QC + queries LUFS tras la pasada principal (los
    // acumuladores ya estan completos; mismo resultado que con loop separado).
    // v0.78: maximo true-peak de la medicion + conteo sobre el techo elegido.
    measTruePeakLin = juce::jmax (measTruePeakLin, float (blockTrue));
    {
        const float ceilLin = juce::Decibels::decibelsToGain (param (ParamIDs::loudnessTruePeakCeiling));
        if (blockTrue > double (ceilLin)) ++tpOverCeilingCount;
        if (blockTrue > 1.0) ++tpOver0Count;
    }
    // El Match "To LUFS" lee el atomico: seguir al parametro (target v0.78).
    loudnessTargetLufsValue.store (param (ParamIDs::loudnessTargetLufs), std::memory_order_relaxed);

    loudnessSamples = std::min (loudnessSamples + size_t (numSamples),
                                size_t (std::ceil (blockSr * 3.0)));

    meterRms.store (rmsCount ? float (std::sqrt (std::max (0.0, rmsSum) / rmsCount)) : 0.0f);

    // ---- v0.30: cadencia de queries loudness (loudnessUpdateBlocks) -----
    // Por defecto cada 8 bloques (~85 ms): entre queries los atomics
    // mantienen el ultimo valor (zero-order hold). add_frames, true peak,
    // RMS y barras siguen por bloque; ningun consumidor de audio lee
    // estos atomics (solo display/Match en el editor). El cruce del
    // warmup consulta siempre para que el primer valor aparezca enseguida.
    const int loudnessN = 1 << juce::jlimit (0, 5, choice (ParamIDs::loudnessUpdateBlocks));
    const size_t loudWarmM = size_t (std::ceil (blockSr * 0.4)); // tier A: mismos valores, una vez por bloque
    const size_t loudWarmS = size_t (std::ceil (blockSr * 3.0));
    const bool warmMReady = loudnessState != nullptr && loudnessSamples >= loudWarmM;
    const bool warmSReady = loudnessState != nullptr && loudnessSamples >= loudWarmS;
    const bool warmCrossed = (warmMReady && !loudnessWarmMSeen)
                           || (warmSReady && !loudnessWarmSSeen);
    loudnessWarmMSeen = loudnessWarmMSeen || warmMReady;
    loudnessWarmSSeen = loudnessWarmSSeen || warmSReady;
    const bool loudReopened = editorVisibleOn && ! loudEditorPrevOn; // tier B: forzar query al reabrir
    loudEditorPrevOn = editorVisibleOn;
    const bool loudnessDoQuery = editorVisibleOn
        && (warmCrossed || loudReopened
            || (loudnessQueryCounter & uint32_t (loudnessN - 1)) == 0u); // tier B: editor cerrado => sin queries (el feed sigue)
    ++loudnessQueryCounter;

    if (loudnessState == nullptr)
    {
        meterLufs.store (-120.0f);
        meterLufsShort.store (-120.0f);
        meterLufsIntegrated.store (-120.0f);
    }
    else if (loudnessDoQuery)
    {
        double lufs = -120;
        if (loudnessState
            && loudnessSamples >= loudWarmM
            && ebur128_loudness_momentary (loudnessState, &lufs) == EBUR128_SUCCESS
            && std::isfinite (lufs))
            meterLufs.store (float (lufs));
        else
            meterLufs.store (-120.0f);

        double shortLufs = -120;
        if (loudnessState
            && loudnessSamples >= loudWarmS
            && ebur128_loudness_shortterm (loudnessState, &shortLufs) == EBUR128_SUCCESS
            && std::isfinite (shortLufs))
            meterLufsShort.store (float (shortLufs));
        else
            meterLufsShort.store (-120.0f);

        // Session Integrated LUFS of the mix (gated BS.1770). Used by the Match
        // menu so reference and mix are compared on the same loudness scale.
        double integratedLufs = -120;
        if (loudnessState
            && loudnessSamples >= loudWarmM
            && ebur128_loudness_global (loudnessState, &integratedLufs) == EBUR128_SUCCESS
            && std::isfinite (integratedLufs))
            meterLufsIntegrated.store (float (integratedLufs));
        else
            meterLufsIntegrated.store (-120.0f);

        // v0.78: LRA (EBU 3342), maximos M/S con su tiempo, LUFS por canal y
        // estadisticas de medicion/QC. Todo en la misma cadencia de query.
        const double elapsedSec = measSr > 0.0 ? double (measSamples) / measSr : 0.0;
        loudnessElapsedSec.store (elapsedSec, std::memory_order_relaxed);

        double lra = -120.0;
        if (loudnessState
            && loudnessSamples >= loudWarmS
            && ebur128_loudness_range (loudnessState, &lra) == EBUR128_SUCCESS
            && std::isfinite (lra))
            meterLra.store (float (lra), std::memory_order_relaxed);
        else
            meterLra.store (-120.0f, std::memory_order_relaxed);

        if (lufs > -119.0 && float (lufs) > lufsMomentaryMax.load (std::memory_order_relaxed))
        {
            lufsMomentaryMax.store (float (lufs), std::memory_order_relaxed);
            lufsMomentaryMaxSec.store (float (elapsedSec), std::memory_order_relaxed);
        }
        if (shortLufs > -119.0 && float (shortLufs) > lufsShortMax.load (std::memory_order_relaxed))
        {
            lufsShortMax.store (float (shortLufs), std::memory_order_relaxed);
            lufsShortMaxSec.store (float (elapsedSec), std::memory_order_relaxed);
        }

        double lufsL = -120.0, lufsR = -120.0;
        if (measSamples >= (unsigned long long) std::ceil (measSr * 0.4))
        {
            if (loudnessStateL
                && ebur128_loudness_global (loudnessStateL, &lufsL) == EBUR128_SUCCESS
                && std::isfinite (lufsL))
                meterLufsL.store (float (lufsL), std::memory_order_relaxed);
            if (loudnessStateR
                && ebur128_loudness_global (loudnessStateR, &lufsR) == EBUR128_SUCCESS
                && std::isfinite (lufsR))
                meterLufsR.store (float (lufsR), std::memory_order_relaxed);
        }

        if (measSamples > 0)
        {
            const double nMeas = double (measSamples);
            const float pkDbL = juce::Decibels::gainToDecibels (measPeakL, -120.0f);
            const float pkDbR = juce::Decibels::gainToDecibels (measPeakR, -120.0f);
            const float rmsDbL = juce::Decibels::gainToDecibels (float (std::sqrt (measSqL / nMeas)), -120.0f);
            const float rmsDbR = juce::Decibels::gainToDecibels (float (std::sqrt (measSqR / nMeas)), -120.0f);
            measPeakDbL.store (pkDbL, std::memory_order_relaxed);
            measPeakDbR.store (pkDbR, std::memory_order_relaxed);
            measRmsDbL.store (rmsDbL, std::memory_order_relaxed);
            measRmsDbR.store (rmsDbR, std::memory_order_relaxed);
            measCrestDbL.store (measSqL > 0.0 ? pkDbL - rmsDbL : -120.0f, std::memory_order_relaxed);
            measCrestDbR.store (measSqR > 0.0 ? pkDbR - rmsDbR : -120.0f, std::memory_order_relaxed);
            measTruePeakDb.store (juce::Decibels::gainToDecibels (measTruePeakLin, -120.0f),
                                  std::memory_order_relaxed);
            measTruePeakOverCeiling.store (tpOverCeilingCount, std::memory_order_relaxed);
            measTruePeakOver0.store (tpOver0Count, std::memory_order_relaxed);

            const double dcL = measSumL / nMeas, dcR = measSumR / nMeas;
            qcDcLinL.store (dcL, std::memory_order_relaxed);
            qcDcLinR.store (dcR, std::memory_order_relaxed);
            qcDcDbL.store (juce::Decibels::gainToDecibels (float (std::abs (dcL)), -120.0f),
                           std::memory_order_relaxed);
            qcDcDbR.store (juce::Decibels::gainToDecibels (float (std::abs (dcR)), -120.0f),
                           std::memory_order_relaxed);
        }
        qcLongestSilenceSec.store (measSr > 0.0 ? double (longestSilenceSamples) / measSr : 0.0,
                                   std::memory_order_relaxed);
        qcSilenceGaps.store (silenceGapCount, std::memory_order_relaxed);
        qcClicksL.store (clickCountL, std::memory_order_relaxed);
        qcClicksR.store (clickCountR, std::memory_order_relaxed);
        qcClickMaxDb.store (juce::Decibels::gainToDecibels (clickMaxLin, -120.0f),
                            std::memory_order_relaxed);
        qcLastClickSec.store (lastClickSec, std::memory_order_relaxed);
    }

    // Metering results (accumulated in the mix loop above) and peak publishing.
    float decay = std::exp (-float (numSamples) / (float (blockSr) * 0.3f));
    peakEnvelope = std::max (pk, peakEnvelope * decay);
    truePeakEnvelope = std::max (float (blockTrue), truePeakEnvelope * decay);
    meterPeak.store (peakEnvelope);
    meterTruePeak.store (truePeakEnvelope);
    // v0.38: mix waveform buckets on the reference timeline. The envelope
    // only grows and is written only while the reference plays, so the
    // mapping mix-bucket <-> reference-time stays meaningful.
    if (! mixWaveMin.empty() && refPlaying.load() && refDuration > 1.0e-9)
    {
        int idx = int (refPlayheadSec.load() / refDuration * double (mixWaveMin.size()));
        idx = juce::jlimit (0, int (mixWaveMin.size()) - 1, idx);
        if (mixBMin < mixWaveMin[size_t (idx)] || mixBMax > mixWaveMax[size_t (idx)])
        {
            mixWaveMin[size_t (idx)] = std::min (mixWaveMin[size_t (idx)], mixBMin);
            mixWaveMax[size_t (idx)] = std::max (mixWaveMax[size_t (idx)], mixBMax);
            mixWaveRevision.fetch_add (1, std::memory_order_relaxed);
        }
    }

    inPeak.store (pk);
    inRms.store (numSamples ? float (std::sqrt (sq / numSamples)) : 0.0f);
    inWidth.store (float (std::sqrt (side / (mid + side + 1e-20))));
    // v0.25 Match %: ancho y crest de A con ventana larga (~1 s). El
    // valor crudo de arriba sigue existiendo para los readouts; el match
    // usa estos para no depender de un bloque de 11.6 ms.
    {
        const double blockSec = double (numSamples) / juce::jmax (1.0, pluginSr);
        const float a = float (1.0 - std::exp (-blockSec / 1.0));   // tau = 1 s
        const double rmsSq = sq / juce::jmax (1, numSamples);
        if (rmsSq > 1.0e-8)                                          // > -80 dBFS
        {
            const double energy = mid + side;
            const float rawW = float (std::sqrt (side / (energy + 1e-20)));
            const float crest = juce::Decibels::gainToDecibels (pk, -120.0f)
                              - juce::Decibels::gainToDecibels (float (std::sqrt (rmsSq)), -120.0f);
            if (! matchMixInit)
            {
                matchWidthSm = rawW; matchCrestMixSm = crest; matchMixInit = true;
            }
            else
            {
                matchWidthSm   += a * (rawW   - matchWidthSm);
                matchCrestMixSm += a * (crest - matchCrestMixSm);
            }
            matchWidthMix.store (matchWidthSm, std::memory_order_relaxed);
            matchCrestMixDb.store (matchCrestMixSm, std::memory_order_relaxed);
        }
    }
    // v0.23: correlacion mix (fase): (Emid-Eside)/(Emid+Eside) = -1..+1.
    const float blockCorr = pearsonFromSums (numSamples, pL, pR, pLL, pRR, pLR);
    inCorr.store (blockCorr, std::memory_order_relaxed);
    // v0.78: Mono & Phase Checker — minimos/cuentas sobre material audible.
    if (numSamples > 0)
    {
        const double nD = double (numSamples);
        const double stereoPow = (pLL + pRR) / (2.0 * nD);
        const double monoPow = (pLL + pRR + 2.0 * pLR) / (4.0 * nD);
        if (stereoPow > 1.0e-6) // > -60 dBFS RMS aprox.: hay material
        {
            const double dtBlk = measSr > 0.0 ? nD / measSr : 0.0;
            chkCorrMinVal = juce::jmin (chkCorrMinVal, blockCorr);
            if (blockCorr < 0.0f) chkBelow0Sec += dtBlk;
            if (blockCorr < 0.2f) chkBelow02SecVal += dtBlk;
            if (monoPow > 1.0e-12 && stereoPow > monoPow)
                chkMonoDropMax = juce::jmax (chkMonoDropMax, 10.0 * std::log10 (stereoPow / monoPow));
            chkSideEnergy += side;
            chkTotalEnergy += (mid + side);
            chkCorrMin.store (chkCorrMinVal, std::memory_order_relaxed);
            chkBelowZeroSec.store (chkBelow0Sec, std::memory_order_relaxed);
            chkBelow02Sec.store (chkBelow02SecVal, std::memory_order_relaxed);
            chkMonoDropDb.store (float (chkMonoDropMax), std::memory_order_relaxed);
            chkSideRatio.store (chkTotalEnergy > 0.0 ? float (chkSideEnergy / chkTotalEnergy) : 0.0f,
                                std::memory_order_relaxed);
        }
    }
    // v0.22 Masterscope: la ventana avanza un bloque por processBlock.
    scopePos.store ((scopeBase + (unsigned) numSamples) & kScopeMask,
                    std::memory_order_relaxed);

    // v0.23 fix: LUFS integrado EN VIVO de la referencia. Se alimenta con los
    // frames audibles del stream B y se publica el global (gated BS.1770) con
    // el mismo gate de 0.4 s que el mix, para que el delta LUFS compare
    // vivo vs vivo y no vivo vs archivo completo.
    if (refScratchFrames > 0 && refLoudnessState != nullptr
        && ebur128_add_frames_float (refLoudnessState, refLoudScratch.data (),
                                     size_t (refScratchFrames)) == EBUR128_SUCCESS)
    {
        refLoudnessSamples += size_t (refScratchFrames);
        const size_t refLoudGate = size_t (std::ceil (pluginSr * 0.4)); // tier A: mismo valor, una vez por bloque
        bool refLoudDue = false; // tier B: cadencia loudnessN como la mezcla; inmediata al cruzar el warmup
        if (refLoudnessSamples >= refLoudGate)
        {
            if (! refLoudGateSeen) { refLoudGateSeen = true; refLoudDue = true; }
            else if ((refLoudnessQueryCounter & uint32_t (loudnessN - 1)) == 0u) refLoudDue = true;
        }
        ++refLoudnessQueryCounter;
        double refIntegrated = -120.0;
        if (refLoudDue
            && ebur128_loudness_global (refLoudnessState, &refIntegrated) == EBUR128_SUCCESS
            && std::isfinite (refIntegrated))
            refLufsIntegratedLive.store (float (refIntegrated), std::memory_order_relaxed);
        // v0.84: TP verdadero EN VIVO de la referencia (maximo acumulado del
        // stream B, oversampling 4x de libebur128): alimenta el modo
        // "Ref. B (en vivo)" del Meter (target + techo adoptados de B).
        if (refLoudDue) // tier B: misma cadencia que el integrado
        {
            float tpDbLive = -120.0f;
            for (int c = 0; c < refLoudnessChannels; ++c)
            {
                double v = 0.0;
                if (ebur128_true_peak (refLoudnessState, unsigned (c), &v) == EBUR128_SUCCESS && v > 0.0)
                    tpDbLive = juce::jmax (tpDbLive, juce::Decibels::gainToDecibels (float (v), -120.0f));
            }
            if (tpDbLive > -119.0f)
                refTruePeakLiveDb.store (tpDbLive, std::memory_order_relaxed);
        }
    }

    // v0.21 Match %: ancho y crest de la referencia para el editor.
    if (refN > 0)
    {
        refWidthVal.store (float (std::sqrt (refSideE / (refMidE + refSideE + 1e-20))));
        // v0.25 Match %: mismo suavizado (~1 s) para el lado de la ref.
        {
            const double blockSec = double (refN) / juce::jmax (1.0, pluginSr);
            const float a = float (1.0 - std::exp (-blockSec / 1.0));   // tau = 1 s
            const double rmsSq = refSq / double (refN);
            if (rmsSq > 1.0e-8)                                          // > -80 dBFS
            {
                const double energy = refMidE + refSideE;
                const float rawW = float (std::sqrt (refSideE / (energy + 1e-20)));
                const float crest = juce::Decibels::gainToDecibels (float (refPk), -120.0f)
                                  - juce::Decibels::gainToDecibels (float (std::sqrt (rmsSq)), -120.0f);
                if (! matchRefInit)
                {
                    matchWidthRefSm = rawW; matchCrestRefSm = crest; matchRefInit = true;
                }
                else
                {
                    matchWidthRefSm += a * (rawW   - matchWidthRefSm);
                    matchCrestRefSm += a * (crest  - matchCrestRefSm);
                }
                matchWidthRef.store (matchWidthRefSm, std::memory_order_relaxed);
                matchCrestRefDb.store (matchCrestRefSm, std::memory_order_relaxed);
            }
        }
        // v0.23: correlacion de la referencia (mismo signo/escala que inCorr).
        refCorr.store (pearsonFromSums (refN, rL, rR, rLL, rRR, rLR),
                       std::memory_order_relaxed);
        refPeakDb.store (juce::Decibels::gainToDecibels (float (refPk), -120.0f));
        refRmsDb.store (juce::Decibels::gainToDecibels (float (std::sqrt (refSq / double (refN))),
                                                        -120.0f));
    }
    else
    {
        refCorr.store (-2.0f, std::memory_order_relaxed);
    }

    // 5 second smoothed mix level used by the loudness match (BluPrint uses a
    // 5 s listen window). One-pole on the mean square keeps it cheap.
    {
        const double blockMean = numSamples ? sq / numSamples : 0.0;
        const double srNow = juce::jmax (8000.0, blockSr);
        const float alpha = float (1.0 - std::exp (-double (numSamples) / (srNow * 5.0)));
        mixMeanSquare += alpha * (float (blockMean) - mixMeanSquare);
        mixRmsDb.store (juce::Decibels::gainToDecibels (std::sqrt (juce::jmax (0.0f, mixMeanSquare)), -120.0f));
    }

    // Publish maximum since editor's previous read
    auto publishMaximum = [] (std::atomic<float>& target, float value)
    {
        float old = target.load (std::memory_order_relaxed);
        while (value > old && !target.compare_exchange_weak (old, value,
                                                              std::memory_order_relaxed,
                                                              std::memory_order_relaxed)) {}
    };

    publishMaximum (pendingSamplePeak, pk);
    publishMaximum (pendingTruePeak, float (blockTrue));
    publishMaximum (pendingPeakL, pkL);
    publishMaximum (pendingPeakR, pkR);

    if (resetMeterPeaks.exchange (false))
    {
        meterPeakMax.store (0);
        meterTruePeakMax.store (0);
        peakHoldRemaining = truePeakHoldRemaining = 0;
    }

    // Separate audio-thread peak holds; 1 second hold, followed by 18 dB/s release
    const double elapsed = double (numSamples) / blockSr;

    auto advanceHold = [elapsed] (float current, float value, double& remaining)
    {
        if (value > 0.0f && value >= current)
        {
            remaining = 1.0;
            return value;
        }
        const double releaseTime = std::max (0.0, elapsed - remaining);
        remaining = std::max (0.0, remaining - elapsed);
        return std::max (value, current * float (std::pow (10.0, -18.0 * releaseTime / 20.0)));
    };

    meterPeakMax.store (advanceHold (meterPeakMax.load(), pk, peakHoldRemaining));
    meterTruePeakMax.store (advanceHold (meterTruePeakMax.load(), float (blockTrue), truePeakHoldRemaining));

    if (ref)
    {
        // Commit this block's mono mix/reference into the latency ring. The
        // lock is held only for the copy, never for the correlation search.
        if (latCapOn) // tier B: sin captura armada no hay commit al ring
        {
            const int count = juce::jmin (numSamples, int (latencyBlockMix.size()));
            {
                const juce::SpinLock::ScopedLockType lock (latencyLock);
                int w = juce::jlimit (0, latencyWindow - 1, latencyWritePos.load());
                const int w0 = w;
                int done = 0;
                while (done < count)
                {
                    const int seg = juce::jmin (count - done, latencyWindow - w);
                    std::copy (latencyBlockMix.begin() + done, latencyBlockMix.begin() + done + seg, latencyMix.begin() + w);
                    std::copy (latencyBlockRef.begin() + done, latencyBlockRef.begin() + done + seg, latencyRef.begin () + w);
                    done += seg;
                    w = 0;
                }
                latencyWritePos.store ((w0 + count) & (latencyWindow - 1)); // tier A: latencyWindow = 4096, potencia de 2
            }
        }

        refPlayheadSec.store (refPosition / srRef);
        if (naturalStop)
            refPlaying.store (false);
    }

    // v0.20 idle-0: tras 2 s de silencio de entrada, dejar de comprometer
    // hops de analisis - el tick del editor encuentra la cola vacia, las
    // series se congelan y no se dispara repintado (estilo REFERENCE3,
    // data-driven). Medicion, mezcla y playback de la referencia de
    // arriba no se tocan: la region reservada de la FIFO simplemente no
    // se compromete y el siguiente bloque la sobrescribe.
    if (pk < 1.0e-3f)
        quietInputSamples.fetch_add (numSamples, std::memory_order_relaxed);
    else
        quietInputSamples.store (0, std::memory_order_relaxed);
    const bool inputIdle = quietInputSamples.load (std::memory_order_relaxed)
                         >= (unsigned long long) (2.0 * juce::jmax (1.0, sampleRate.load ())); 
    fifo.finishedWrite ((inputIdle || ! vizAnalysisOn) ? 0 : len1 + len2); // v0.84 opt

    // Count dropped samples (diagnostic only)
    if (numSamples > len1 + len2)
        analysisDropped.fetch_add (static_cast<unsigned long long> (numSamples - len1 - len2),
                                   std::memory_order_relaxed);

    // ---- DSP Processing -------------------------------------------------
    // v0.28 (Fase 1): the seven meter .process() fan-out calls were removed.
    // Phase 0 profiling measured ~27% of processBlock for outputs with no
    // readers (0 uses of the members/getters in Source/ and tests/): bars
    // come from the FIFO+popFFT path, LUFS/TP/Match from the ebur128
    // atomics above, and references from their own path. The cheap config
    // setters below stay so a consumer can be re-enabled safely.
    peakMeter.setTruePeak (flag (ParamIDs::useTruePeak));
    static const float peakScales[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
    peakMeter.setScale (peakScales[juce::jlimit (0, 4, choice (ParamIDs::peakMeterScale))]);

    // The editor's RTA bank (rtaLive) runs on the UI timer from popFFT, so the
    // processor copy is no longer advanced on the audio thread.

    // Transparent passthrough
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    // v0.84 preview del Banco de stems: SOLO suena si la UI lo activo
    // (previewOn). Inactivo, el camino de audio es identico (passthrough).
    if (previewOn.load (std::memory_order_relaxed))
    {
        if (cachedPreviewBuf != nullptr && cachedPreviewBuf->getNumChannels() > 0
            && cachedPreviewBuf->getNumSamples() > 0)
        {
            const int pLen = cachedPreviewBuf->getNumSamples();
            const int pCh = cachedPreviewBuf->getNumChannels();
            juce::int64 p = previewPos.load (std::memory_order_relaxed);
            const juce::int64 remain = juce::jmax (juce::int64 (0), juce::int64 (pLen) - p);
            const int nCopy = int (juce::jmin (juce::int64 (numSamples), remain));
            const int outCh = buffer.getNumChannels();
            for (int ch = 0; ch < outCh; ++ch)
            {
                float* dst = buffer.getWritePointer (ch);
                const float* src = cachedPreviewBuf->getReadPointer (juce::jmin (ch, pCh - 1));
                for (int i = 0; i < nCopy; ++i)
                    dst[i] = src[int (p) + i];
                for (int i = nCopy; i < numSamples; ++i)
                    dst[i] = 0.0f;
            }
            p += nCopy;
            if (p >= pLen)
            {
                p = pLen;
                previewOn.store (false, std::memory_order_relaxed);
            }
            previewPos.store (p, std::memory_order_relaxed);
        }
        else
        {
            previewOn.store (false, std::memory_order_relaxed);
        }
    }
}

//==============================================================================
bool SpectrumProcessor::popFFT (std::array<float, hop>& dst,
                                std::array<float, hop>* second,
                                std::array<float, hop>* refLeft,
                                std::array<float, hop>* refRight,
                                bool* matchesCurrentMode,
                                std::array<float, hop>* rawLeft,
                                std::array<float, hop>* rawRight,
                                std::array<float, hop>* rawRefLeft,
                                std::array<float, hop>* rawRefRight)
{
    if (fifo.getNumReady() < hop)
    {
        // v0.25: cuando el DAW deja de llamar a processBlock (Stop) la FIFO
        // nunca vuelve a llenarse y el display del editor se congela en el
        // ultimo frame en vez de decaer al piso. Se emite un hop de silencio
        // limitado a tiempo real para que la misma pelota (release) del
        // analizador lleve las barras al suelo, igual que con silencio.
        if (! popSeenRealHop)
            return false;

        if ((uiVizMask.load (std::memory_order_relaxed) & kVizSpectrum) == 0)
            return false; // tier B: sin Spectrum a la vista no se emiten hops de silencio

        const juce::uint32 now = juce::Time::getMillisecondCounter();
        if (now - lastRealHopMs < 150)   // llego audio real hace poco: esperar
            return false;

        const juce::uint32 hopPeriodMs = (juce::uint32) juce::jmax (1.0,
                        1000.0 * double (hop) / juce::jmax (1.0, sampleRate.load()));
        if (now < nextSilentHopMs)        // ritmo: un hop por hop de tiempo real
            return false;
        if (nextSilentHopMs + 2 * hopPeriodMs < now)   // recorta atrasos largos
            nextSilentHopMs = now;
        nextSilentHopMs += hopPeriodMs;

        dst.fill (0.0f);
        if (second)          second->fill (0.0f);
        if (refLeft)         refLeft->fill (0.0f);
        if (refRight)        refRight->fill (0.0f);
        if (rawLeft)         rawLeft->fill (0.0f);
        if (rawRight)        rawRight->fill (0.0f);
        if (rawRefLeft)      rawRefLeft->fill (0.0f);
        if (rawRefRight)     rawRefRight->fill (0.0f);
        if (matchesCurrentMode) *matchesCurrentMode = true;
        return true;
    }

    popSeenRealHop = true;
    lastRealHopMs  = juce::Time::getMillisecondCounter();

    int s1, l1, s2, l2;
    fifo.prepareToRead (hop, s1, l1, s2, l2);

    bool consistent = true;
    int current = analysisChannel.load (std::memory_order_relaxed);

    for (int i = 0; i < l1 + l2; ++i)
    {
        auto idx = size_t (i < l1 ? s1 + i : s2 + i - l1);
        consistent = consistent && fifoMode[idx] == current;

        dst[size_t (i)] = fifoData[idx];
        // Tier A: en modo != 3 el canal derecho no se escribio en la FIFO
        // (era copia de fifoData/fifoRef); se rellena aca con el mismo valor.
        if (second)     (*second)[size_t (i)] = fifoMode[idx] == 3 ? fifoDataRight[idx] : fifoData[idx];
        if (refLeft)    (*refLeft)[size_t (i)] = fifoRef[idx];
        if (refRight)   (*refRight)[size_t (i)] = fifoMode[idx] == 3 ? fifoRefRight[idx] : fifoRef[idx];
        if (rawLeft)    (*rawLeft)[size_t (i)] = fifoRawLeft[idx];
        if (rawRight)    (*rawRight)[size_t (i)] = fifoRawRight[idx];
        if (rawRefLeft)  (*rawRefLeft)[size_t (i)] = fifoRawRefLeft[idx];
        if (rawRefRight) (*rawRefRight)[size_t (i)] = fifoRawRefRight[idx];
    }

    fifo.finishedRead (l1 + l2);

    if (matchesCurrentMode)
        *matchesCurrentMode = consistent;

    return l1 + l2 == hop;
}

//==============================================================================
std::shared_ptr<SpectrumProcessor::Reference>
SpectrumProcessor::createReferenceFromFile (const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
#if JUCE_WINDOWS
    fm.registerFormat (new MediaFoundationAudioFormat(), false); // v0.84: MP4/ALAC/AAC via Media Foundation
#endif
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (!reader)
    {
        error = "No se pudo abrir el archivo de audio.";
        return {};
    }
    if (reader->lengthInSamples < 2
        || reader->numChannels == 0
        || reader->sampleRate <= 0
        || reader->lengthInSamples > juce::int64 (reader->sampleRate * 600))
    {
        error = "El audio debe durar entre 2 muestras y 10 minutos.";
        return {};
    }

    auto r = std::make_shared<Reference>();
    r->name = file.getFileNameWithoutExtension();
    r->path = file.getFullPathName();
    r->sampleRate = reader->sampleRate;
    r->audio.setSize (int (std::min (2u, reader->numChannels)), int (reader->lengthInSamples));
    if (!reader->read (&r->audio, 0, r->audio.getNumSamples(), 0, true, true))
    {
        error = "Error de lectura.";
        return {};
    }

    // Compute average spectrum for reference
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::hann);
    std::array<double, bins> sum{};
    std::array<float, size * 2> data{};
    int frames = 0;
    constexpr int refHop = hop;

    for (int start = 0; start + size <= r->audio.getNumSamples(); start += refHop)
    {
        data.fill (0);
        for (int i = 0; i < size; ++i)
        {
            float x = r->audio.getSample (0, start + i);
            if (r->audio.getNumChannels() > 1)
                x = (x + r->audio.getSample (1, start + i)) * 0.5f;
            data[size_t (i)] = x;
        }
        window.multiplyWithWindowingTable (data.data(), size);
        fft.performFrequencyOnlyForwardTransform (data.data());
        for (int i = 0; i < bins; ++i)
        {
            double v = data[size_t (i)] / (size * 0.5);
            sum[size_t (i)] += v * v;
        }
        ++frames;
    }

    for (int i = 0; i < bins; ++i)
        r->spectrum[size_t (i)] = frames
            ? juce::Decibels::gainToDecibels (float (std::sqrt (sum[size_t (i)] / frames)), -120.0f)
            : -120.0f;

    // Waveform overview: one min/max bucket per column of the reference pane.
    {
        constexpr int wavePoints = 2048;
        const int n = r->audio.getNumSamples();
        const int channels = r->audio.getNumChannels();
        r->waveMin.assign (wavePoints, 0.0f);
        r->waveMax.assign (wavePoints, 0.0f);
        // v0.84 (auditoria): mixWaveMin/Max los lee/escribe el hilo de
        // audio; un assign aca podia realocar mientras tanto (race sobre
        // la estructura del vector). El tamano se asegura en
        // prepareToPlay; aca solo se rellenan a cero si ya tienen el
        // tamano correcto (mismo efecto visible, sin realloc).
        if ((int) mixWaveMin.size() == wavePoints)
            std::fill (mixWaveMin.begin(), mixWaveMin.end(), 0.0f);
        if ((int) mixWaveMax.size() == wavePoints)
            std::fill (mixWaveMax.begin(), mixWaveMax.end(), 0.0f);
        mixWaveRevision.store (0);

        double sumSquares = 0.0;
        juce::int64 measured = 0;

        for (int p = 0; p < wavePoints; ++p)
        {
            const int s0 = int (juce::int64 (p) * n / wavePoints);
            const int s1 = juce::jmax (s0 + 1, int (juce::int64 (p + 1) * n / wavePoints));
            float mn = 0.0f, mx = 0.0f;

            for (int s = s0; s < juce::jmin (s1, n); ++s)
            {
                float x = r->audio.getSample (0, s);
                if (channels > 1)
                    x = 0.5f * (x + r->audio.getSample (1, s));
                mn = juce::jmin (mn, x);
                mx = juce::jmax (mx, x);
                sumSquares += double (x) * x;
                ++measured;
            }

            r->waveMin[size_t (p)] = mn;
            r->waveMax[size_t (p)] = mx;
        }

        if (measured > 0)
            r->levelDb = float (juce::Decibels::gainToDecibels (
                std::sqrt (sumSquares / double (measured)), -120.0));
    }

    // Integrated LUFS of the complete file, cached once. Match falls back to
    // this value when the reference has no marked region.
    r->integratedLufsDb = measureIntegratedLufs (r->audio, r->sampleRate, 0.0, r->durationSec());

    // Cached for the delta's internal -14 LUFS levelling and for the small
    // A-B dB marker; the bar graph keeps showing the real levels.
    refIntegratedLufsDb.store (r->integratedLufsDb);

    // ---- Fingerprint: crest, stereo width and L/R correlation ----------
    {
        const int n = r->audio.getNumSamples();
        const int ch = r->audio.getNumChannels();
        double sumL2 = 0.0, sumR2 = 0.0, sumLR = 0.0, sumL = 0.0, sumR = 0.0;
        double sumMid2 = 0.0, sumSide2 = 0.0;
        float peak = 0.0f;

        for (int s = 0; s < n; ++s)
        {
            const float l = r->audio.getSample (0, s);
            const float rr = ch > 1 ? r->audio.getSample (1, s) : l;
            sumL2 += double (l) * l;
            sumR2 += double (rr) * rr;
            sumLR += double (l) * rr;
            sumL += l;
            sumR += rr;
            const double mid = 0.5 * (double (l) + rr);
            const double side = 0.5 * (double (l) - rr);
            sumMid2 += mid * mid;
            sumSide2 += side * side;
            peak = juce::jmax (peak, juce::jmax (std::abs (l), std::abs (rr)));
        }

        r->peakDb = juce::Decibels::gainToDecibels (peak, -120.0f);
        const double total = double (n) * double (juce::jmax (1, ch));
        const double rms = total > 0.0 ? std::sqrt ((sumL2 + sumR2) / total) : 0.0;
        const float rmsDb = float (juce::Decibels::gainToDecibels (rms, -120.0));
        r->crestDb = juce::jmax (0.0f, r->peakDb - rmsDb);

        const double midSide = sumMid2 + sumSide2;
        r->stereoWidth = midSide > 0.0 ? float (std::sqrt (sumSide2 / midSide)) : 0.0f;
        r->correlation = sumL2 * sumR2 > 0.0
            ? pearsonFromSums (double (n), sumL, sumR, sumL2, sumR2, sumLR)
            : 1.0f;
    }

    r->regionStartSec = 0.0;
    r->regionEndSec = r->durationSec();

    return r;
}

bool SpectrumProcessor::loadReferenceIntoSlot (const juce::File& file, int slotIndex, juce::String& error)
{
    auto r = createReferenceFromFile (file, error);
    if (! r)
        return false;

    const juce::ScopedLock lock (refsLock);
    if (standaloneOn_.load (std::memory_order_relaxed))
    {
        standaloneOn_.store (false, std::memory_order_relaxed);
        standaloneRef_.reset();
        standaloneSavedSlot_ = -1;
    }
    if (slotIndex >= 0)
    {
        if (slotIndex >= int (references.size()))
            references.resize (size_t (slotIndex) + 1);
        references[size_t (slotIndex)] = r;
    }
    else
    {
        references.push_back (r);
    }

    active = r;
    rebuildResampleTable (r->sampleRate, sampleRate.load());
    refPosition = 0;
    resetReferenceTransport (*r);
    refRevision.fetch_add (1);
    return true;
}

bool SpectrumProcessor::loadReference (const juce::File& file, juce::String& error)
{
    return loadReferenceIntoSlot (file, -1, error);
}

//==============================================================================
void SpectrumProcessor::resetReferenceTransport (const Reference& r)
{
    const double duration = r.durationSec();
    const double start = juce::jlimit (0.0, duration, r.regionStartSec);
    const double end = juce::jlimit (start, duration, r.regionEndSec > start ? r.regionEndSec : duration);

    refDurationSec.store (duration);
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refPlayheadSec.store (start);
    refSeekSec.store (start);
    refSelectedCue.store (r.selectedCue >= 0 && r.selectedCue < maxReferenceCues
                              && r.cues[size_t (r.selectedCue)].active ? r.selectedCue : -1);
    refGainDb.store (r.gainDb);
    refActiveLoopPoint.store (r.activeLoopPoint);
    refPosition = start * r.sampleRate;
}

double SpectrumProcessor::referenceDuration() const
{
    return refDurationSec.load();
}

double SpectrumProcessor::referencePosition() const
{
    return refPlayheadSec.load();
}

void SpectrumProcessor::setReferencePosition (double seconds)
{
    const double start = refRegionStartSec.load();
    const double end = refRegionEndSec.load();
    const double target = juce::jlimit (start, juce::jmax (start, end), seconds);
    refSeekSec.store (target);
    refPlayheadSec.store (target);
}

void SpectrumProcessor::setReferenceRegion (double startSeconds, double endSeconds)
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const double duration = active->durationSec();
    double start = juce::jlimit (0.0, duration, startSeconds);
    double end = juce::jlimit (0.0, duration, endSeconds);

    if (end < start)
        std::swap (start, end);
    if (end - start < 0.05)
        end = juce::jmin (duration, start + 0.05);

    active->regionStartSec = start;
    active->regionEndSec = end;
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refSeekSec.store (start);
    refPlayheadSec.store (start);
    refPosition = start * active->sampleRate;
    refRevision.fetch_add (1);
}

// v0.22: ultimos samples mono de mezcla y ref para el osciloscopio.
void SpectrumProcessor::copyScopeWindow (float* mixOut, float* refOut, int n) const
{
    if (n <= 0)
        return;
    const int m = juce::jmin (n, scopeLen);
    const unsigned base = scopePos.load (std::memory_order_relaxed);
    for (int i = 0; i < m; ++i)
    {
        const unsigned idx = (base + (unsigned) (scopeLen - m) + (unsigned) i)
                             & kScopeMask;
        mixOut[i] = scopeMixData[idx].load (std::memory_order_relaxed);
        refOut[i] = scopeRefData[idx].load (std::memory_order_relaxed);
    }
    for (int i = m; i < n; ++i)
        mixOut[i] = refOut[i] = 0.0f;
}

bool SpectrumProcessor::autoLoopLoudestSection (double preferredSpanSec)
{
    // v0.84 (auditoria): copia del shared_ptr para mantener vivo el objeto
    // durante todo el escaneo (antes puntero crudo tras soltar el lock).
    std::shared_ptr<Reference> hold;
    {
        const juce::ScopedLock lock (refsLock);
        hold = active;
    }
    Reference* r = hold.get();
    if (r == nullptr || r->audio.getNumSamples() < 64)
        return false;

    // Message-thread only: los swaps de ref ocurren en este mismo hilo,
    // asi que el escaneo corre sin el lock y jamas bloquea el hilo de
    // audio (que solo try-lockea refsLock).
    const double sr = r->sampleRate > 0.0 ? r->sampleRate : 44100.0;
    const double duration = r->durationSec();
    if (duration < 0.5)
        return false;

    double span = preferredSpanSec;
    if (span < 0.5)
        span = juce::jmin (8.0, duration * 0.5);
    span = juce::jmin (span, duration);

    const int n = r->audio.getNumSamples();
    const int ch = r->audio.getNumChannels();
    const int hop = juce::jmax (1, int (sr * 0.02));          // envolvente de 20 ms
    const double hopSec = double (hop) / sr;
    const int hops = n / hop;
    if (hops < 2)
        return false;

    std::vector<double> env (size_t (hops), 0.0);
    for (int h = 0; h < hops; ++h)
    {
        double acc = 0.0;
        const int s0 = h * hop;
        for (int c = 0; c < ch; ++c)
        {
            const float* d = r->audio.getReadPointer (c, s0);
            for (int i = 0; i < hop; ++i)
                acc += double (d[i]) * double (d[i]);
        }
        env[size_t (h)] = acc;
    }

    // Ventana deslizante de 'span' sobre la energia -> argmax.
    const int win = juce::jmax (1, int (span / hopSec + 0.5));
    double run = 0.0, best = -1.0;
    int bestH = 0;
    for (int h = 0; h < hops; ++h)
    {
        run += env[size_t (h)];
        if (h >= win)
            run -= env[size_t (h - win)];
        if (h >= win - 1 && run > best)
        {
            best = run;
            bestH = h - win + 1;
        }
    }

    const double start = juce::jlimit (0.0, juce::jmax (0.0, duration - span),
                                       double (bestH) * hopSec);
    const double end = juce::jmin (duration, start + span);
    {
        const juce::ScopedLock lock (refsLock);
        if (active.get() != r)      // el swap ocurrio durante el escaneo
            return false;
        r->regionStartSec = start;
        r->regionEndSec = end;
        refRegionStartSec.store (start);
        refRegionEndSec.store (end);
        refSeekSec.store (start);
        refPlayheadSec.store (start);
        refPosition = start * r->sampleRate;
        refRevision.fetch_add (1);
    }
    return true;
}

double SpectrumProcessor::referenceRegionStart() const
{
    return refRegionStartSec.load();
}

double SpectrumProcessor::referenceRegionEnd() const
{
    return refRegionEndSec.load();
}

void SpectrumProcessor::setReferenceLoop (bool shouldLoop)        { refLoopEnabled.store (shouldLoop); }
bool SpectrumProcessor::isReferenceLoop() const                   { return refLoopEnabled.load(); }
void SpectrumProcessor::setReferencePlaying (bool shouldPlay)
{
    // A manual transport action overrides the automatic host pause.
    refAutoPausedByHost.store (false);
    refPlaying.store (shouldPlay);
}
bool SpectrumProcessor::isReferencePlaying() const                { return refPlaying.load(); }

double SpectrumProcessor::referenceBpm() const
{
    const juce::ScopedLock lock (refsLock);
    if (active && active->bpm > 1.0)
        return active->bpm;

    const double host = hostBpmValue.load();
    return host > 1.0 ? host : 120.0;
}

double SpectrumProcessor::hostBpm() const // v0.82
{
    return hostBpmValue.load();
}

bool SpectrumProcessor::referenceHasTempo() const
{
    const juce::ScopedLock lock (refsLock);
    if (active && active->bpm > 1.0)
        return true;
    return hostBpmValue.load() > 1.0;
}

double SpectrumProcessor::referenceBarSeconds() const
{
    const double bpm = juce::jlimit (40.0, 300.0, referenceBpm());
    const int num = juce::jlimit (1, 64, hostTimeSigNum.load());
    const int den = juce::jlimit (1, 32, hostTimeSigDenom.load());
    return double (num) * (60.0 / bpm) * (4.0 / double (den));
}

void SpectrumProcessor::setReferenceBpm (double bpm)
{
    const juce::ScopedLock lock (refsLock);
    if (active)
        active->bpm = bpm > 0.0 ? juce::jlimit (40.0, 300.0, bpm) : 0.0;
}

double SpectrumProcessor::quantizeReferenceTime (double seconds) const
{
    const double bpm = juce::jlimit (40.0, 300.0, referenceBpm());
    const double beat = 60.0 / bpm;
    double snapped = std::round (juce::jmax (0.0, seconds) / beat) * beat;
    const double duration = referenceDuration();
    if (duration > 1.0e-9)
        snapped = juce::jlimit (0.0, duration, snapped);
    return snapped;
}

void SpectrumProcessor::setReferenceSync (bool shouldSync)
{
    refSyncEnabled.store (shouldSync);
    if (shouldSync)
        refPlaybackMode.store (int (RefPlaybackMode::Sync));
    else if (referencePlaybackMode() == RefPlaybackMode::Sync)
        refPlaybackMode.store (int (RefPlaybackMode::Manual));
}
bool SpectrumProcessor::isReferenceSync() const                { return refSyncEnabled.load(); }
void SpectrumProcessor::setReferenceSyncOffset (double seconds)   { refSyncOffsetSec.store (juce::jlimit (-600.0, 600.0, seconds)); }
double SpectrumProcessor::referenceSyncOffset() const             { return refSyncOffsetSec.load(); }
void SpectrumProcessor::setReferenceWaveViewMode (int mode)       { refWaveViewMode.store (juce::jlimit (0, 2, mode)); }
int SpectrumProcessor::referenceWaveViewMode() const              { return refWaveViewMode.load(); }
int SpectrumProcessor::referenceMixWaveRevision() const           { return mixWaveRevision.load(); }
const std::vector<float>& SpectrumProcessor::referenceMixWaveMin() const { return mixWaveMin; }
const std::vector<float>& SpectrumProcessor::referenceMixWaveMax() const { return mixWaveMax; }
void SpectrumProcessor::setReferenceOverlap (bool shouldOverlap)  { refOverlapEnabled.store (shouldOverlap); }
bool SpectrumProcessor::isReferenceOverlap() const                { return refOverlapEnabled.load(); }
void SpectrumProcessor::setReferenceOverlapGain (float gain)      { refOverlapGain.store (juce::jlimit (0.0f, 2.0f, gain)); }
float SpectrumProcessor::referenceOverlapGain() const             { return refOverlapGain.load(); }

void SpectrumProcessor::setMixGainDb (float decibels)             { mixGainDbValue.store (juce::jlimit (-18.0f, 18.0f, decibels)); }
float SpectrumProcessor::mixGainDb() const                        { return mixGainDbValue.load(); }
void SpectrumProcessor::setReferenceStreamGainDb (float decibels) { refStreamGainDbValue.store (juce::jlimit (-18.0f, 18.0f, decibels)); }
float SpectrumProcessor::referenceStreamGainDb() const            { return refStreamGainDbValue.load(); }
float SpectrumProcessor::referenceIntegratedLufs() const          { return refIntegratedLufsDb.load(); }

float SpectrumProcessor::referenceIntegratedLufsLive() const
{
    const float live = refLufsIntegratedLive.load (std::memory_order_relaxed);
    return live > -119.0f ? live : refIntegratedLufsDb.load();
}

float SpectrumProcessor::referenceTruePeakLive() const
{
    return refTruePeakLiveDb.load (std::memory_order_relaxed);
}

void SpectrumProcessor::setMonitorMode (int mode) { monitorModeValue.store (juce::jlimit (0, 7, mode), std::memory_order_relaxed); }
int SpectrumProcessor::getMonitorMode() const      { return monitorModeValue.load (std::memory_order_relaxed); }

void SpectrumProcessor::resetLoudnessMeasurement()
{
    loudnessResetRequested.store (true, std::memory_order_relaxed);
}


bool SpectrumProcessor::startAbxTrial()
{
    if (! hasLoadedReference())
        return false;
    // Igualar B con A en loudness integrado antes de elegir X (ciego justo).
    matchReferenceLevel (LoudnessMatchMode::ToA);
    const bool isB = juce::Random::getSystemRandom().nextBool();
    abxAnswerIsB.store (isB, std::memory_order_relaxed);
    abxRevealed.store (false, std::memory_order_relaxed);
    abxActive.store (true, std::memory_order_relaxed);
    audition.store (isB, std::memory_order_relaxed);
    setReferencePlaying (true);
    return true;
}

bool SpectrumProcessor::answerAbx (bool guessIsB)
{
    if (! abxActive.load (std::memory_order_relaxed))
        return false;
    const bool correct = guessIsB == abxAnswerIsB.load (std::memory_order_relaxed);
    abxTrials.fetch_add (1, std::memory_order_relaxed);
    if (correct)
        abxCorrect.fetch_add (1, std::memory_order_relaxed);
    abxRevealed.store (true, std::memory_order_relaxed);
    return correct;
}

void SpectrumProcessor::endAbx()
{
    abxActive.store (false, std::memory_order_relaxed);
}
void SpectrumProcessor::setReferenceSampleOffset (int samples)    { refSampleOffsetValue.store (juce::jlimit (-48000, 48000, samples)); }
int SpectrumProcessor::referenceSampleOffset() const              { return refSampleOffsetValue.load(); }

void SpectrumProcessor::setLoudnessMatchMode (LoudnessMatchMode mode)
{
    loudnessMatchModeValue.store (juce::jlimit (0, 3, int (mode)));
}
SpectrumProcessor::LoudnessMatchMode SpectrumProcessor::loudnessMatchMode() const
{
    return static_cast<LoudnessMatchMode> (loudnessMatchModeValue.load());
}

void SpectrumProcessor::setReferenceSyncFromHost()
{
    const double host = lastHostTimeSec.load();
    if (host >= 0.0)
        setReferenceSyncOffset (-host);
}
double SpectrumProcessor::lastHostTime() const
{
    return lastHostTimeSec.load();
}

std::vector<float> SpectrumProcessor::referenceWaveMin() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? active->waveMin : std::vector<float>();
}

std::vector<float> SpectrumProcessor::referenceWaveMax() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? active->waveMax : std::vector<float>();
}

int SpectrumProcessor::referenceCueCount() const
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return 0;

    int count = 0;
    for (const auto& cue : active->cues)
        if (cue.active)
            ++count;
    return count;
}

bool SpectrumProcessor::referenceCueActive (int index) const
{
    const juce::ScopedLock lock (refsLock);
    return active && index >= 0 && index < maxReferenceCues
        && active->cues[size_t (index)].active;
}

double SpectrumProcessor::referenceCueTime (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (active && index >= 0 && index < maxReferenceCues && active->cues[size_t (index)].active)
        return active->cues[size_t (index)].seconds;
    return 0.0;
}

juce::String SpectrumProcessor::referenceCueName (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (active && index >= 0 && index < maxReferenceCues && active->cues[size_t (index)].active)
        return active->cues[size_t (index)].name;
    return {};
}

void SpectrumProcessor::addReferenceCue (double seconds, const juce::String& name)
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const double duration = active->durationSec();
    int slot = -1;
    for (int i = 0; i < maxReferenceCues; ++i)
        if (! active->cues[size_t (i)].active) { slot = i; break; }

    // Metric AB exposes five fixed slots. When all are used the selected slot
    // is reused (or the nearest cue in time) instead of renumbering the bank.
    if (slot < 0)
    {
        slot = refSelectedCue.load();
        if (slot < 0 || slot >= maxReferenceCues)
        {
            double best = 1.0e9;
            slot = 0;
            for (int i = 0; i < maxReferenceCues; ++i)
            {
                const double d = std::abs (active->cues[size_t (i)].seconds - seconds);
                if (d < best) { best = d; slot = i; }
            }
        }
    }

    auto& cue = active->cues[size_t (slot)];
    cue = Cue{};
    cue.seconds = juce::jlimit (0.0, duration, seconds);
    cue.name = name.isNotEmpty() ? name : ("Cue " + juce::String (slot + 1));
    cue.active = true;
    refSelectedCue.store (slot);
    active->selectedCue = slot;
    refRevision.fetch_add (1);
}

void SpectrumProcessor::setReferenceCue (int slot, double seconds, const juce::String& name)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || slot < 0 || slot >= maxReferenceCues)
        return;

    const double duration = active->durationSec();
    auto& cue = active->cues[size_t (slot)];
    cue.seconds = juce::jlimit (0.0, duration, seconds);
    cue.name = name.isNotEmpty() ? name : ("Cue " + juce::String (slot + 1));
    cue.active = true;
    cue.loop = false;
    cue.loopEndSec = -1.0;
    refSelectedCue.store (slot);
    active->selectedCue = slot;
    refRevision.fetch_add (1);
}

void SpectrumProcessor::removeReferenceCue (int index)
{
    const juce::ScopedLock lock (refsLock);
    if (active && index >= 0 && index < maxReferenceCues)
    {
        active->cues[size_t (index)] = Cue{};
        const int selected = refSelectedCue.load();
        if (selected == index)
        {
            refSelectedCue.store (-1);
            active->selectedCue = -1;
        }
        refRevision.fetch_add (1);
    }
}

void SpectrumProcessor::clearReferenceCues()
{
    const juce::ScopedLock lock (refsLock);
    if (active)
    {
        active->cues.fill (Cue{});
        refSelectedCue.store (-1);
        active->selectedCue = -1;
        refRevision.fetch_add (1);
    }
}

void SpectrumProcessor::renameReferenceCue (int index, const juce::String& name)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return;

    auto& cue = active->cues[size_t (index)];
    cue.name = name.trim().isNotEmpty() ? name.trim()
                                        : ("Cue " + juce::String (index + 1));
    refRevision.fetch_add (1);
}

int SpectrumProcessor::referenceSelectedCue() const
{
    return refSelectedCue.load();
}

void SpectrumProcessor::selectReferenceCue (int index, bool startPlayback)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return;

    const auto& cue = active->cues[size_t (index)];
    const double duration = active->durationSec();
    const double start = juce::jlimit (0.0, duration, cue.seconds);
    double end = cue.loopEndSec > start + 0.05 ? cue.loopEndSec
                                                : (active->regionEndSec > start + 0.05
                                                       ? active->regionEndSec : duration);
    end = juce::jlimit (start + 0.05, duration, end);
    if (end <= start) end = duration;

    refSelectedCue.store (index);
    active->selectedCue = index;
    active->regionStartSec = start;
    active->regionEndSec = end;
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refLoopEnabled.store (cue.loop);
    refSeekSec.store (start);
    refPlayheadSec.store (start);
    refPosition = start * active->sampleRate;
    if (startPlayback)
        refPlaying.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::selectAdjacentReferenceCue (int direction)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || direction == 0)
        return;

    std::vector<int> order;
    for (int i = 0; i < maxReferenceCues; ++i)
        if (active->cues[size_t (i)].active)
            order.push_back (i);

    if (order.empty())
        return;

    std::sort (order.begin(), order.end(), [this] (int a, int b)
    {
        return active->cues[size_t (a)].seconds < active->cues[size_t (b)].seconds;
    });

    const int selected = refSelectedCue.load();
    int position = -1;
    for (int i = 0; i < int (order.size()); ++i)
        if (order[size_t (i)] == selected) { position = i; break; }

    int target = 0;
    if (position < 0)
        target = direction > 0 ? 0 : int (order.size()) - 1;
    else
        target = (position + (direction > 0 ? 1 : -1) + int (order.size())) % int (order.size());

    const int slot = order[size_t (target)];
    const auto& cue = active->cues[size_t (slot)];
    const double duration = active->durationSec();
    const double start = juce::jlimit (0.0, duration, cue.seconds);
    double end = cue.loopEndSec > start + 0.05 ? cue.loopEndSec
                                                : (active->regionEndSec > start + 0.05
                                                       ? active->regionEndSec : duration);
    end = juce::jlimit (start + 0.05, duration, end);

    refSelectedCue.store (slot);
    active->selectedCue = slot;
    active->regionStartSec = start;
    active->regionEndSec = end;
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refLoopEnabled.store (cue.loop);
    refSeekSec.store (start);
    refPlayheadSec.store (start);
    refPosition = start * active->sampleRate;
    refPlaying.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::clearReferenceCueSelection()
{
    const juce::ScopedLock lock (refsLock);
    refSelectedCue.store (-1);
    if (active != nullptr)
        active->selectedCue = -1;
    refRevision.fetch_add (1);
}

double SpectrumProcessor::referenceCueLoopEnd (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (active && index >= 0 && index < maxReferenceCues && active->cues[size_t (index)].active)
        return active->cues[size_t (index)].loopEndSec;
    return -1.0;
}

bool SpectrumProcessor::referenceCueLoopEnabled (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (active && index >= 0 && index < maxReferenceCues && active->cues[size_t (index)].active)
        return active->cues[size_t (index)].loop;
    return false;
}

bool SpectrumProcessor::referenceCueLoopSet (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return false;

    const auto& cue = active->cues[size_t (index)];
    return cue.loopEndSec > cue.seconds + 0.05;
}

void SpectrumProcessor::setReferenceCueLoopEnd (int index, double seconds)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return;

    auto& cue = active->cues[size_t (index)];
    const double duration = active->durationSec();
    cue.loopEndSec = juce::jlimit (cue.seconds + 0.05, duration, seconds);
    cue.loop = cue.loopEndSec > cue.seconds + 0.05;

    if (refSelectedCue.load() == index)
    {
        active->regionStartSec = cue.seconds;
        active->regionEndSec = cue.loopEndSec;
        refRegionStartSec.store (cue.seconds);
        refRegionEndSec.store (cue.loopEndSec);
        refLoopEnabled.store (cue.loop);
    }
    refRevision.fetch_add (1);
}

void SpectrumProcessor::setReferenceCueLoopEnabled (int index, bool shouldLoop)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return;

    auto& cue = active->cues[size_t (index)];
    cue.loop = shouldLoop;
    if (shouldLoop && cue.loopEndSec <= cue.seconds + 0.05)
        cue.loopEndSec = juce::jmin (active->durationSec(), cue.seconds + 8.0);

    if (refSelectedCue.load() == index)
    {
        const double end = cue.loop ? cue.loopEndSec : active->regionEndSec;
        active->regionStartSec = cue.seconds;
        active->regionEndSec = end;
        refRegionStartSec.store (cue.seconds);
        refRegionEndSec.store (end);
        refLoopEnabled.store (cue.loop);
    }
    refRevision.fetch_add (1);
}

void SpectrumProcessor::moveReferenceCue (int index, double seconds)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || index < 0 || index >= maxReferenceCues || ! active->cues[size_t (index)].active)
        return;

    const double duration = active->durationSec();
    auto& cue = active->cues[size_t (index)];
    const double delta = juce::jlimit (0.0, duration, seconds) - cue.seconds;
    cue.seconds = juce::jlimit (0.0, duration, cue.seconds + delta);
    if (cue.loopEndSec > 0.0)
        cue.loopEndSec = juce::jlimit (cue.seconds + 0.05, duration, cue.loopEndSec + delta);

    if (refSelectedCue.load() == index)
    {
        active->regionStartSec = cue.seconds;
        if (cue.loop) active->regionEndSec = cue.loopEndSec;
        refRegionStartSec.store (cue.seconds);
        if (cue.loop) refRegionEndSec.store (cue.loopEndSec);
        refSeekSec.store (cue.seconds);
        refPlayheadSec.store (cue.seconds);
        refPosition = cue.seconds * active->sampleRate;
    }
    refRevision.fetch_add (1);
}

void SpectrumProcessor::resetReferenceLoop()
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const double duration = active->durationSec();
    active->regionStartSec = 0.0;
    active->regionEndSec = duration;
    refRegionStartSec.store (0.0);
    refRegionEndSec.store (duration);
    refSeekSec.store (0.0);
    refPlayheadSec.store (0.0);
    refPosition = 0.0;
    refLoopEnabled.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::deleteReferenceLoopMarker()
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const int selected = refSelectedCue.load();
    if (selected >= 0 && selected < maxReferenceCues && active->cues[size_t (selected)].active)
    {
        auto& cue = active->cues[size_t (selected)];
        cue.loopEndSec = -1.0;
        cue.loop = false;
        const double duration = active->durationSec();
        const double end = duration > cue.seconds + 0.05 ? duration : cue.seconds + 0.05;
        active->regionStartSec = cue.seconds;
        active->regionEndSec = end;
        refRegionStartSec.store (cue.seconds);
        refRegionEndSec.store (end);
    }
    refLoopEnabled.store (false);
    refRevision.fetch_add (1);
}

bool SpectrumProcessor::referenceLoopIsFullTrack() const
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return true;

    const double duration = active->durationSec();
    const double start = refRegionStartSec.load();
    const double end = refRegionEndSec.load();
    return start <= 1.0e-4 && end >= duration - 1.0e-4;
}

void SpectrumProcessor::doubleReferenceLoop()
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const double duration = active->durationSec();
    double start = juce::jlimit (0.0, duration, refRegionStartSec.load());
    double end = juce::jlimit (start, duration, refRegionEndSec.load());
    if (end <= start + 0.05)
    {
        start = 0.0;
        end = duration;
    }

    const double length = end - start;
    const double newEnd = juce::jmin (duration, start + length * 2.0);
    if (newEnd <= start + 0.05)
        return;

    const int selected = refSelectedCue.load();
    if (selected >= 0 && selected < maxReferenceCues && active->cues[size_t (selected)].active)
    {
        auto& cue = active->cues[size_t (selected)];
        cue.loopEndSec = newEnd;
        cue.loop = true;
    }

    active->regionStartSec = start;
    active->regionEndSec = newEnd;
    refRegionStartSec.store (start);
    refRegionEndSec.store (newEnd);
    refLoopEnabled.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::halveReferenceLoop()
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return;

    const double duration = active->durationSec();
    const double start = juce::jlimit (0.0, duration, refRegionStartSec.load());
    double end = juce::jlimit (start, duration, refRegionEndSec.load());
    if (end <= start + 0.05)
        return;

    const double length = end - start;
    const double newEnd = juce::jmax (start + 0.05, start + length * 0.5);
    if (newEnd >= end - 1.0e-6)
        return;

    const int selected = refSelectedCue.load();
    if (selected >= 0 && selected < maxReferenceCues && active->cues[size_t (selected)].active)
    {
        auto& cue = active->cues[size_t (selected)];
        cue.loopEndSec = newEnd;
        cue.loop = true;
    }

    active->regionStartSec = start;
    active->regionEndSec = newEnd;
    refRegionStartSec.store (start);
    refRegionEndSec.store (newEnd);
    refLoopEnabled.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::moveReferenceLoop (int direction)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || direction == 0)
        return;

    const double duration = active->durationSec();
    double start = juce::jlimit (0.0, duration, refRegionStartSec.load());
    double end = juce::jlimit (start, duration, refRegionEndSec.load());
    if (end <= start + 0.05)
    {
        start = 0.0;
        end = duration;
    }

    const double length = end - start;

    // Step by the loop's own length rounded to whole bars when a tempo is
    // known (Metric AB moves the loop forward/backward "retaining the same
    // size" in bar steps); referenceBpm() chains track BPM -> host ->120.
    double step = length;
    {
        const double barSec = referenceBarSeconds();
        const double bars = juce::jmax (1.0, std::round (length / barSec));
        step = bars * barSec;
    }
    const double delta = (direction > 0 ? step : -step);
    start = juce::jlimit (0.0, juce::jmax (0.0, duration - length), start + delta);
    end = start + length;

    const int selected = refSelectedCue.load();
    if (selected >= 0 && selected < maxReferenceCues && active->cues[size_t (selected)].active)
    {
        auto& cue = active->cues[size_t (selected)];
        cue.seconds = start;
        cue.loopEndSec = end;
        cue.loop = true;
    }

    active->regionStartSec = start;
    active->regionEndSec = end;
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refSeekSec.store (start);
    refPlayheadSec.store (start);
    refPosition = start * active->sampleRate;
    refLoopEnabled.store (true);
    refRevision.fetch_add (1);
}

//==============================================================================
// BluPrint style recallable loop points (I-IV)
bool SpectrumProcessor::referenceLoopPointSet (int point) const
{
    const juce::ScopedLock lock (refsLock);
    return active && point >= 0 && point < referenceLoopPoints
        && active->loopPoints[size_t (point)].set;
}

double SpectrumProcessor::referenceLoopPointStart (int point) const
{
    const juce::ScopedLock lock (refsLock);
    return (active && point >= 0 && point < referenceLoopPoints)
        ? active->loopPoints[size_t (point)].startSec : -1.0;
}

double SpectrumProcessor::referenceLoopPointEnd (int point) const
{
    const juce::ScopedLock lock (refsLock);
    return (active && point >= 0 && point < referenceLoopPoints)
        ? active->loopPoints[size_t (point)].endSec : -1.0;
}

int SpectrumProcessor::referenceActiveLoopPoint() const
{
    return refActiveLoopPoint.load();
}

void SpectrumProcessor::storeReferenceLoopPoint (int point)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || point < 0 || point >= referenceLoopPoints)
        return;

    const double duration = active->durationSec();
    double start = juce::jlimit (0.0, duration, refRegionStartSec.load());
    double end = juce::jlimit (0.0, duration, refRegionEndSec.load());
    if (end <= start + 0.05)
    {
        start = 0.0;
        end = duration;
    }

    auto& lp = active->loopPoints[size_t (point)];
    lp.startSec = start;
    lp.endSec = end;
    lp.set = true;
    active->activeLoopPoint = point;
    refActiveLoopPoint.store (point);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::applyReferenceLoopPoint (int point)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || point < 0 || point >= referenceLoopPoints)
        return;

    const auto& lp = active->loopPoints[size_t (point)];
    if (! lp.set)
        return;

    const double duration = active->durationSec();
    const double start = juce::jlimit (0.0, duration, lp.startSec);
    const double end = juce::jlimit (start + 0.05, duration, lp.endSec);

    active->regionStartSec = start;
    active->regionEndSec = end;
    active->activeLoopPoint = point;
    refRegionStartSec.store (start);
    refRegionEndSec.store (end);
    refSeekSec.store (start);
    refPlayheadSec.store (start);
    refPosition = start * active->sampleRate;
    refActiveLoopPoint.store (point);
    refLoopEnabled.store (true);
    refRevision.fetch_add (1);
}

void SpectrumProcessor::clearReferenceLoopPoint (int point)
{
    const juce::ScopedLock lock (refsLock);
    if (! active || point < 0 || point >= referenceLoopPoints)
        return;

    active->loopPoints[size_t (point)] = LoopPoint{};
    if (active->activeLoopPoint == point)
    {
        active->activeLoopPoint = -1;
        refActiveLoopPoint.store (-1);
    }
    refRevision.fetch_add (1);
}

//==============================================================================
// Per-reference trim and a 5 second loudness match against the mix.
float SpectrumProcessor::referenceGainDb (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()))
        return references[size_t (index)]->gainDb;
    return active ? active->gainDb : 0.0f;
}

void SpectrumProcessor::setReferenceGainDb (float decibels, int index)
{
    const juce::ScopedLock lock (refsLock);
    auto apply = [this, decibels] (const std::shared_ptr<Reference>& r)
    {
        r->gainDb = juce::jlimit (-18.0f, 18.0f, decibels);
        if (r == active)
            refGainDb.store (r->gainDb);
    };

    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        apply (references[size_t (index)]);
    else if (active)
        apply (active);
    refRevision.fetch_add (1);
}

juce::String SpectrumProcessor::referenceGainsSnapshot (bool allReferences) const
{
    const juce::ScopedLock lock (refsLock);
    juce::String out;
    auto appendGain = [&out] (int index, float gainDb)
    {
        if (out.isNotEmpty())
            out += ";";
        out += juce::String (index) + ":" + juce::String (gainDb, 3);
    };

    if (allReferences)
    {
        for (int i = 0; i < int (references.size()); ++i)
            if (references[size_t (i)] != nullptr)
                appendGain (i, references[size_t (i)]->gainDb);
    }
    else if (active)
    {
        for (int i = 0; i < int (references.size()); ++i)
        {
            if (references[size_t (i)] == active)
            {
                appendGain (i, active->gainDb);
                break;
            }
        }
    }
    return out;
}

bool SpectrumProcessor::matchReferenceLevel (LoudnessMatchMode mode)
{
    // v0.84 (glitches): la medicion LUFS puede tardar (integrar una region
    // o el tema entero); antes corria con refsLock tomado y el hilo de
    // audio salteaba la referencia en cada bloque. Ahora: foto bajo lock,
    // medicion sin lock (el audio de la referencia es inmutable tras la
    // carga), aplicacion bajo lock verificando que sigue siendo la activa.
    std::shared_ptr<Reference> act;
    {
        const juce::ScopedLock lock (refsLock);
        act = active;
    }
    if (! act)
        return false;

    const bool rmsMode = static_cast<bool> (getUiSetting ("matchRms", false));
    const float mixDb = rmsMode ? mixRmsDb.load() : mixIntegratedLufs();
    const float refDb = rmsMode ? act->levelDb : matchLufsFor (*act);
    const float target = loudnessTargetLufsValue.load();
    auto gain = [] (float value) { return juce::jlimit (-18.0f, 18.0f, value); };

    const bool haveMix = std::isfinite (mixDb) && mixDb > -119.0f;
    const bool haveRef = std::isfinite (refDb) && refDb > -119.0f;
    // En modo RMS no hay objetivo en LUFS: Match LUFS no aplica.
    if (rmsMode && mode == LoudnessMatchMode::ToLufs)
        return false;
    if (mode == LoudnessMatchMode::ToLufs ? ! haveRef : (! haveMix || ! haveRef))
        return false;

    const juce::ScopedLock lock (refsLock);
    if (active != act)
        return false;

    switch (mode)
    {
        case LoudnessMatchMode::ToA:
            act->gainDb = gain (mixDb - refDb);
            refGainDb.store (act->gainDb);
            break;

        case LoudnessMatchMode::ToB:
            mixGainDbValue.store (gain (refDb - mixDb));
            break;

        case LoudnessMatchMode::ToLowest:
        {
            const float low = juce::jmin (mixDb, refDb);
            act->gainDb = gain (low - refDb);
            refGainDb.store (act->gainDb);
            mixGainDbValue.store (gain (low - mixDb));
            break;
        }

        case LoudnessMatchMode::ToLufs:
            act->gainDb = gain (target - refDb);
            refGainDb.store (act->gainDb);
            if (haveMix)
                mixGainDbValue.store (gain (target - mixDb));
            break;
    }

    refRevision.fetch_add (1);
    return true;
}

bool SpectrumProcessor::matchAllReferences (LoudnessMatchMode mode)
{
    // v0.84 (glitches): foto de punteros bajo lock, medicion sin lock,
    // aplicacion bajo lock solo a las referencias que sigan cargadas
    // (misma semantica que antes, sin retener refsLock midiendo).
    std::vector<std::shared_ptr<Reference>> refs;
    std::shared_ptr<Reference> act;
    {
        const juce::ScopedLock lock (refsLock);
        refs = references;
        act = active;
    }
    if (refs.empty())
        return false;

    const bool rmsMode = static_cast<bool> (getUiSetting ("matchRms", false));
    const float mixDb = rmsMode ? mixRmsDb.load() : mixIntegratedLufs();
    const float target = loudnessTargetLufsValue.load();
    const bool haveMix = std::isfinite (mixDb) && mixDb > -119.0f;
    auto gain = [] (float value) { return juce::jlimit (-18.0f, 18.0f, value); };
    if (rmsMode && mode == LoudnessMatchMode::ToLufs)
        return false;

    auto levelFor = [rmsMode] (const Reference& r) { return rmsMode ? r.levelDb : matchLufsFor (r); };

    if (mode == LoudnessMatchMode::ToB)
    {
        const float refDb = act ? levelFor (*act) : -120.0f;
        if (! haveMix || ! std::isfinite (refDb) || refDb <= -119.0f)
            return false;
        mixGainDbValue.store (gain (refDb - mixDb));
        return true;
    }

    struct Measured { std::shared_ptr<Reference> ref; float level; };
    std::vector<Measured> measured;
    for (const auto& r : refs)
    {
        if (r == nullptr) continue;
        const float level = levelFor (*r);
        if (std::isfinite (level) && level > -119.0f)
            measured.push_back ({ r, level });
    }

    const juce::ScopedLock lock (refsLock);
    auto stillLoaded = [this] (const std::shared_ptr<Reference>& r)
    {
        for (const auto& cur : references)
            if (cur == r) return true;
        return false;
    };

    if (mode == LoudnessMatchMode::ToLowest)
    {
        float lowest = haveMix ? mixDb : 1.0e9f;
        for (const auto& m : measured)
            lowest = juce::jmin (lowest, m.level);
        if (lowest > 1.0e8f)
            return false;

        if (haveMix)
            mixGainDbValue.store (gain (lowest - mixDb));
        for (const auto& m : measured)
            if (stillLoaded (m.ref))
                m.ref->gainDb = gain (lowest - m.level);
        if (active)
            refGainDb.store (active->gainDb);
        refRevision.fetch_add (1);
        return true;
    }

    bool applied = false;
    for (const auto& m : measured)
    {
        if (! stillLoaded (m.ref))
            continue;

        if (mode == LoudnessMatchMode::ToA)
        {
            if (! haveMix) continue;
            m.ref->gainDb = gain (mixDb - m.level);
        }
        else if (mode == LoudnessMatchMode::ToLufs)
        {
            m.ref->gainDb = gain (target - m.level);
        }
        else
        {
            continue;
        }
        applied = true;
    }

    if (active)
        refGainDb.store (active->gainDb);
    // Paridad con el simple: en modo a -14 LUFS tambien va la mezcla.
    if (applied && mode == LoudnessMatchMode::ToLufs && haveMix)
        mixGainDbValue.store (gain (target - mixDb));
    if (applied)
        refRevision.fetch_add (1);
    return applied;
}

float SpectrumProcessor::mixLevelDb() const
{
    return mixRmsDb.load();
}

float SpectrumProcessor::referenceLevelDb() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? active->levelDb : -120.0f;
}

float SpectrumProcessor::referenceRegionLufs() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? matchLufsFor (*active) : -120.0f;
}

//==============================================================================
// Reference fingerprint
float SpectrumProcessor::referenceCrestDb (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        return references[size_t (index)]->crestDb;
    return active ? active->crestDb : 0.0f;
}

float SpectrumProcessor::referenceStereoWidth (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        return references[size_t (index)]->stereoWidth;
    return active ? active->stereoWidth : 0.0f;
}

float SpectrumProcessor::referenceCorrelation (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        return references[size_t (index)]->correlation;
    return active ? active->correlation : 1.0f;
}

float SpectrumProcessor::referencePeakDb (int index) const
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        return references[size_t (index)]->peakDb;
    return active ? active->peakDb : -120.0f;
}

juce::String SpectrumProcessor::referenceFingerprintText (int index) const
{
    const juce::ScopedLock lock (refsLock);
    const Reference* r = nullptr;
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        r = references[size_t (index)].get();
    else if (active)
        r = active.get();

    if (r == nullptr)
        return "Sin referencia";

    // Spectral centroid from the cached average spectrum: a single number
    // that describes the spectral balance without needing the audio.
    double centroidNum = 0.0, centroidDen = 0.0;
    const double sr = r->sampleRate > 0.0 ? r->sampleRate : 44100.0;
    for (int i = 0; i < bins; ++i)
    {
        const double f = double (i) * sr / double (size);
        if (f < 20.0) continue;
        const double power = std::pow (10.0, double (r->spectrum[size_t (i)]) / 10.0);
        centroidNum += f * power;
        centroidDen += power;
    }
    const double centroid = centroidDen > 1.0e-12 ? centroidNum / centroidDen : 0.0;

    juce::String text;
    text << r->name
         << "\nLUFS Integrated: " << juce::String (r->integratedLufsDb, 1)
         << "\nPeak: " << juce::String (r->peakDb, 1) << " dBFS"
         << "\nRMS (nivel): " << juce::String (r->levelDb, 1) << " dBFS"
         << "\nCrest factor: " << juce::String (r->crestDb, 1) << " dB"
         << "\nStereo width: " << juce::String (r->stereoWidth * 100.0f, 1) << " %"
         << "\nCorrelacion L/R: " << juce::String (r->correlation, 2)
         << "\nCentro espectral: " << juce::String (centroid, 0) << " Hz"
         << "\nDuracion: " << juce::String (r->durationSec(), 1) << " s";
    return text;
}

//==============================================================================
// Band audition
void SpectrumProcessor::setBandAudition (int mode, float lowHz, float highHz)
{
    bandAuditionModeValue.store (juce::jlimit (0, 2, mode));
    const float lo = juce::jlimit (10.0f, 22000.0f, juce::jmin (lowHz, highHz));
    const float hi = juce::jlimit (lo + 1.0f, 24000.0f, juce::jmax (lowHz, highHz));
    bandAuditionLowHz.store (lo);
    bandAuditionHighHz.store (hi);
    bandAuditionDirty.store (true);
}

int SpectrumProcessor::bandAuditionMode() const
{
    return bandAuditionModeValue.load();
}

float SpectrumProcessor::bandAuditionLow() const
{
    return bandAuditionLowHz.load();
}

float SpectrumProcessor::bandAuditionHigh() const
{
    return bandAuditionHighHz.load();
}

void SpectrumProcessor::rebuildBandAuditionFilters (double sr)
{
    const float lo = bandAuditionLowHz.load();
    const float hi = bandAuditionHighHz.load();
    const float fc = std::sqrt (lo * hi);
    const float q  = juce::jlimit (0.20f, 8.0f,
                                   fc / juce::jmax (1.0f, hi - lo) * 0.7071f);
    const auto bp = Biquad::bandPass (fc, q, float (juce::jmax (8000.0, sr)));
    for (auto& f : bandAuditionFilters)
    {
        f = bp;
        f.reset();
    }
}

//==============================================================================
// Automatic latency compensation
void SpectrumProcessor::ensureLatencyBuffers()
{
    if (int (latencyMix.size()) != latencyWindow)
    {
        latencyMix.assign (size_t (latencyWindow), 0.0f);
        latencyRef.assign (size_t (latencyWindow), 0.0f);
        latencyWritePos.store (0);
    }
    if (int (latencyBlockMix.size()) != latencyBlockMax)
    {
        latencyBlockMix.assign (size_t (latencyBlockMax), 0.0f);
        latencyBlockRef.assign (size_t (latencyBlockMax), 0.0f);
    }
}

int SpectrumProcessor::estimateReferenceLatency (int maxLagSamples)
{
    const int n = latencyWindow;
    std::vector<float> mix (size_t (n), 0.0f), ref (size_t (n), 0.0f);
    ensureLatencyBuffers();

    // Snapshot the ring under the lock (cheap), then correlate outside it so
    // the audio thread never waits for the full search.
    {
        const juce::SpinLock::ScopedLockType lock (latencyLock);
        const int w = juce::jlimit (0, n - 1, latencyWritePos.load());
        for (int i = 0; i < n; ++i)
        {
            const int idx = (w + i) % n;
            mix[size_t (i)] = latencyMix[size_t (idx)];
            ref[size_t (i)] = latencyRef[size_t (idx)];
        }
    }

    double energyMix = 0.0, energyRef = 0.0;
    for (int i = 0; i < n; ++i)
    {
        energyMix += double (mix[size_t (i)]) * mix[size_t (i)];
        energyRef += double (ref[size_t (i)]) * ref[size_t (i)];
    }

    // Nothing to correlate (silent mix or reference).
    if (energyMix < 1.0e-9 || energyRef < 1.0e-9)
    {
        lastLatencyScoreValue.store (0.0f);
        return refSampleOffsetValue.load();
    }

    const int maxLag = juce::jlimit (1, n / 3, maxLagSamples);
    int bestLag = 0;
    double bestScore = -2.0;

    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        const int start = juce::jmax (0, lag);
        const int end   = juce::jmin (n, n + lag);
        if (end - start < 64)
            continue;

        double dot = 0.0, em = 0.0, er = 0.0;
        for (int i = start; i < end; ++i)
        {
            const double a = mix[size_t (i)];
            const double b = ref[size_t (i - lag)];
            dot += a * b;
            em += a * a;
            er += b * b;
        }

        const double denom = std::sqrt (em * er);
        const double score = denom > 0.0 ? dot / denom : -2.0;
        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }

    lastLatencyScoreValue.store (float (bestScore));

    // Weak match: different material, leave the manual trim untouched.
    if (bestScore < 0.35)
        return refSampleOffsetValue.load();

    refSampleOffsetValue.store (bestLag);
    return bestLag;
}

float SpectrumProcessor::mixIntegratedLufs() const
{
    const float lufs = meterLufsIntegrated.load();
    if (std::isfinite (lufs) && lufs > -119.0f)
        return lufs;
    return mixRmsDb.load();
}

void SpectrumProcessor::setReferencePlaybackMode (RefPlaybackMode mode)
{
    refPlaybackMode.store (int (mode));
    refSyncEnabled.store (mode == RefPlaybackMode::Sync);
}SpectrumProcessor::RefPlaybackMode SpectrumProcessor::referencePlaybackMode() const
{
    return static_cast<RefPlaybackMode> (refPlaybackMode.load());
}


int SpectrumProcessor::referenceRevision() const
{
    return refRevision.load();
}

void SpectrumProcessor::selectReference (int index)
{
    const juce::ScopedLock lock (refsLock);
    if (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
    {
        if (standaloneOn_.load (std::memory_order_relaxed))
        {
            standaloneOn_.store (false, std::memory_order_relaxed);
            standaloneRef_.reset();
            standaloneSavedSlot_ = -1;
        }
        active = references[size_t (index)];
        rebuildResampleTable (active->sampleRate, sampleRate.load());
        refPosition = 0;
        resetReferenceTransport (*active);
    }
    refRevision.fetch_add (1);
}

bool SpectrumProcessor::referenceSpectrumSnapshot (int index, std::array<float, bins>& outSpectrum,
                                                   double& outSampleRate, float& outGainDb) const
{
    const juce::ScopedLock lock (refsLock);
    if (index < 0 || index >= int (references.size()) || references[size_t (index)] == nullptr)
        return false;
    const auto& r = references[size_t (index)];
    outSpectrum = r->spectrum;
    outSampleRate = r->sampleRate;
    outGainDb = r->gainDb;
    return true;
}

bool SpectrumProcessor::referenceFingerprint (int index, ReferenceFingerprint& out) const
{
    const juce::ScopedLock lock (refsLock);
    if (index < 0 || index >= int (references.size()) || references[size_t (index)] == nullptr)
        return false;
    const auto& r = references[size_t (index)];
    out.name = r->name.isNotEmpty() ? r->name : juce::File (r->path).getFileName();
    out.gainDb = r->gainDb;
    out.levelDb = r->levelDb;
    out.integratedLufsDb = r->integratedLufsDb;
    out.crestDb = r->crestDb;
    out.stereoWidth = r->stereoWidth;
    out.correlation = r->correlation;
    out.peakDb = r->peakDb;
    return true;
}

void SpectrumProcessor::selectNextReference (int direction)
{
    const juce::ScopedLock lock (refsLock);
    const int count = int (references.size());

    int current = -1;
    for (int i = 0; i < count; ++i)
        if (references[size_t (i)] == active) { current = i; break; }

    for (int step = 1; step <= count; ++step)
    {
        int target = current < 0 ? 0 : current + (direction >= 0 ? step : -step);
        target = ((target % count) + count) % count;
        if (references[size_t (target)] != nullptr)
        {
            active = references[size_t (target)];
        rebuildResampleTable (active->sampleRate, sampleRate.load());
            refPosition = 0;
            resetReferenceTransport (*active);
            refRevision.fetch_add (1);
            return;
        }
    }
}

bool SpectrumProcessor::removeReference (int index)
{
    const juce::ScopedLock lock (refsLock);
    if (index < 0 || index >= int (references.size()))
        return false;

    const bool wasActive = references[size_t (index)] == active;
    references[size_t (index)].reset();

    if (std::all_of (references.begin(), references.end(),
                     [] (const std::shared_ptr<Reference>& r) { return r == nullptr; }))
    {
        active.reset();
        refDurationSec.store (0.0);
        refRegionStartSec.store (0.0);
        refRegionEndSec.store (-1.0);
        refPlayheadSec.store (0.0);
        refSeekSec.store (-1.0);
        refPlaying.store (false);
        refGainDb.store (0.0f);
        refPosition = 0.0;
    }
    else if (wasActive)
    {
        int next = juce::jmin (index, int (references.size()) - 1);
        if (references[size_t (next)] == nullptr)
        {
            int found = -1;
            for (int d = 1; d < int (references.size()) && found < 0; ++d)
            {
                if (next - d >= 0 && references[size_t (next - d)] != nullptr) found = next - d;
                else if (next + d < int (references.size()) && references[size_t (next + d)] != nullptr) found = next + d;
            }
            next = found;
        }

        if (next >= 0)
        {
            active = references[size_t (next)];
        rebuildResampleTable (active->sampleRate, sampleRate.load());
            refPosition = 0.0;
            resetReferenceTransport (*active);
        }
        else
        {
            active.reset();
            refDurationSec.store (0.0);
            refPlayheadSec.store (0.0);
            refPlaying.store (false);
        }
    }

    refRevision.fetch_add (1);
    return true;
}

void SpectrumProcessor::clearReferences()
{
    const juce::ScopedLock lock (refsLock);
    references.clear();
    active.reset();
    refDurationSec.store (0.0);
    refRegionStartSec.store (0.0);
    refRegionEndSec.store (-1.0);
    refPlayheadSec.store (0.0);
    refSeekSec.store (-1.0);
    refPlaying.store (false);
    refGainDb.store (0.0f);
    refPosition = 0.0;
    refRevision.fetch_add (1);
}

int SpectrumProcessor::referenceCount() const
{
    const juce::ScopedLock lock (refsLock);
    return int (references.size());
}

bool SpectrumProcessor::hasLoadedReference() const
{
    const juce::ScopedLock lock (refsLock);
    for (const auto& r : references)
        if (r != nullptr)
            return true;
    return false;
}

juce::String SpectrumProcessor::referenceName (int index) const
{
    const juce::ScopedLock lock (refsLock);
    return (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        ? references[size_t (index)]->name
        : juce::String();
}

juce::String SpectrumProcessor::referencePath (int index) const // v0.82
{
    const juce::ScopedLock lock (refsLock);
    return (index >= 0 && index < int (references.size()) && references[size_t (index)] != nullptr)
        ? references[size_t (index)]->path
        : juce::String();
}

juce::String SpectrumProcessor::activeReferenceName() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? active->name : juce::String();
}

int SpectrumProcessor::activeReferenceIndex() const
{
    const juce::ScopedLock lock (refsLock);
    if (! active)
        return -1;

    for (int i = 0; i < int (references.size()); ++i)
        if (references[size_t (i)] == active)
            return i;
    return -1;
}

void SpectrumProcessor::setStemAuditionBuffer (std::shared_ptr<juce::AudioBuffer<float>> buf)
{
    const juce::ScopedLock lock (refsLock);
    const bool ok = buf != nullptr && active && buf->getNumChannels() >= 1
                 && buf->getNumSamples() == active->audio.getNumSamples();
    stemBufShared = ok ? std::move (buf) : nullptr;
    stemAuditionOn.store (ok, std::memory_order_relaxed);
}

void SpectrumProcessor::clearStemAudition()
{
    const juce::ScopedLock lock (refsLock);
    stemBufShared.reset();
    stemAuditionOn.store (false, std::memory_order_relaxed);
}

void SpectrumProcessor::setPreviewBuffer (std::shared_ptr<juce::AudioBuffer<float>> buf)
{
    const juce::ScopedLock lock (refsLock);
    const bool ok = buf != nullptr && buf->getNumChannels() >= 1 && buf->getNumSamples() >= 2;
    previewBufShared = ok ? std::move (buf) : nullptr;
    previewLen.store (ok ? juce::int64 (previewBufShared->getNumSamples()) : juce::int64 (0),
                      std::memory_order_relaxed);
    previewPos.store (0, std::memory_order_relaxed);
    previewOn.store (ok, std::memory_order_relaxed);
}

void SpectrumProcessor::clearPreview()
{
    const juce::ScopedLock lock (refsLock);
    previewBufShared.reset();
    previewLen.store (0, std::memory_order_relaxed);
    previewPos.store (0, std::memory_order_relaxed);
    previewOn.store (false, std::memory_order_relaxed);
}

void SpectrumProcessor::setPreviewActive (bool on)
{
    previewOn.store (on && previewLen.load (std::memory_order_relaxed) > 0,
                     std::memory_order_relaxed);
}

void SpectrumProcessor::setPreviewPositionSamples (juce::int64 pos)
{
    const juce::int64 len = previewLen.load (std::memory_order_relaxed);
    previewPos.store (juce::jlimit (juce::int64 (0), juce::jmax (juce::int64 (0), len), pos),
                      std::memory_order_relaxed);
}

bool SpectrumProcessor::setStandaloneReferenceFromFile (const juce::File& file,
                                                          const juce::String& displayName,
                                                          juce::String& error)
{
    auto r = createReferenceFromFile (file, error);
    if (! r)
        return false;
    if (displayName.isNotEmpty())
        r->name = displayName;

    const juce::ScopedLock lock (refsLock);
    if (! standaloneOn_.load (std::memory_order_relaxed))
    {
        int saved = -1;
        for (int i = 0; i < int (references.size()); ++i)
            if (references[size_t (i)] == active)
                saved = i;
        standaloneSavedSlot_ = saved;
    }
    standaloneRef_ = r;
    standaloneOn_.store (true, std::memory_order_relaxed);
    active = r;
    rebuildResampleTable (r->sampleRate, sampleRate.load());
    refPosition = 0;
    resetReferenceTransport (*r);
    refRevision.fetch_add (1);
    return true;
}

void SpectrumProcessor::clearStandaloneReference()
{
    const juce::ScopedLock lock (refsLock);
    if (! standaloneOn_.load (std::memory_order_relaxed))
        return;
    standaloneOn_.store (false, std::memory_order_relaxed);
    standaloneRef_.reset();
    const int saved = standaloneSavedSlot_;
    standaloneSavedSlot_ = -1;
    if (saved >= 0 && saved < int (references.size()) && references[size_t (saved)] != nullptr)
    {
        active = references[size_t (saved)];
        rebuildResampleTable (active->sampleRate, sampleRate.load());
        refPosition = 0;
        resetReferenceTransport (*active);
    }
    else
    {
        active.reset();
        rebuildResampleTable (-1.0, sampleRate.load());
        refPosition = 0;
        refDurationSec.store (0.0);
        refRegionStartSec.store (0.0);
        refRegionEndSec.store (-1.0);
        refPlayheadSec.store (0.0);
        refSeekSec.store (-1.0);
        refSelectedCue.store (-1);
        refGainDb.store (0.0f);
    }
    refRevision.fetch_add (1);
}

std::array<float, SpectrumProcessor::bins> SpectrumProcessor::referenceSpectrum() const
{
    const juce::ScopedLock lock (refsLock);
    if (active)
        return active->spectrum;
    std::array<float, bins> out;
    out.fill (-120);
    return out;
}

double SpectrumProcessor::referenceSampleRate() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? active->sampleRate : sampleRate.load();
}

juce::int64 SpectrumProcessor::referenceLengthSamples() const
{
    const juce::ScopedLock lock (refsLock);
    return active ? juce::int64 (active->audio.getNumSamples()) : juce::int64 (0);
}

//==============================================================================
void SpectrumProcessor::setUiSetting (const juce::Identifier& key, const juce::var& value)
{
    const juce::ScopedLock lock (uiLock);
    uiSettings.setProperty (key, value, nullptr);
}

juce::var SpectrumProcessor::getUiSetting (const juce::Identifier& key, const juce::var& fallback) const
{
    const juce::ScopedLock lock (uiLock);
    return uiSettings.getProperty (key, fallback);
}

//==============================================================================
juce::ValueTree SpectrumProcessor::serializeReferences() const
{
    juce::ValueTree refs ("References");
    const juce::ScopedLock lock (refsLock);

    if (active)
    {
        refs.setProperty ("activeReference", active->path, nullptr);
        for (int i = 0; i < int (references.size()); ++i)
            if (references[size_t (i)] == active) { refs.setProperty ("activeReferenceSlot", i, nullptr); break; }
    }

    for (int slot = 0; slot < int (references.size()); ++slot)
    {
        const auto& r = references[size_t (slot)];
        if (r == nullptr)
            continue;

        juce::ValueTree node ("Reference");
        node.setProperty ("slot", slot, nullptr);
        node.setProperty ("path", r->path, nullptr);
        node.setProperty ("regionStart", r->regionStartSec, nullptr);
        node.setProperty ("regionEnd", r->regionEndSec, nullptr);
        node.setProperty ("bpm", r->bpm, nullptr);
        node.setProperty ("gainDb", r->gainDb, nullptr);
        node.setProperty ("activeLoopPoint", r->activeLoopPoint, nullptr);

        // Fingerprint: kept in the preset so a set can still describe its
        // references when the audio files are not loaded.
        node.setProperty ("crestDb", r->crestDb, nullptr);
        node.setProperty ("stereoWidth", r->stereoWidth, nullptr);
        node.setProperty ("correlation", r->correlation, nullptr);
        node.setProperty ("peakDb", r->peakDb, nullptr);

        // Average spectrum (512 dB values) so a set can describe the spectral
        // fingerprint even when the audio files are unavailable.
        {
            juce::String spectrumText;
            spectrumText.preallocateBytes (size_t (bins) * 7);
            for (int i = 0; i < bins; ++i)
            {
                spectrumText << juce::String (r->spectrum[size_t (i)], 1);
                if (i + 1 < bins)
                    spectrumText << ",";
            }
            node.setProperty ("spectrum", spectrumText, nullptr);
        }

        juce::Array<juce::var> loopArray;
        for (const auto& lp : r->loopPoints)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("set", lp.set);
            obj->setProperty ("start", lp.startSec);
            obj->setProperty ("end", lp.endSec);
            loopArray.add (juce::var (obj));
        }
        node.setProperty ("loopPoints", juce::JSON::toString (juce::var (loopArray)), nullptr);

        juce::Array<juce::var> cueArray;
        for (int c = 0; c < maxReferenceCues; ++c)
        {
            const auto& cue = r->cues[size_t (c)];
            if (! cue.active)
                continue;

            auto* obj = new juce::DynamicObject();
            obj->setProperty ("slot", c);
            obj->setProperty ("seconds", cue.seconds);
            obj->setProperty ("loopEnd", cue.loopEndSec);
            obj->setProperty ("loop", cue.loop);
            obj->setProperty ("name", cue.name);
            cueArray.add (juce::var (obj));
        }
        node.setProperty ("cues", juce::JSON::toString (juce::var (cueArray)), nullptr);
        node.setProperty ("selectedCue", r->selectedCue, nullptr);
        node.setProperty ("playbackMode", refPlaybackMode.load(), nullptr);

        refs.addChild (node, -1, nullptr);
    }

    return refs;
}

bool SpectrumProcessor::restoreReferences (const juce::ValueTree& source, juce::String& error)
{
    const juce::ScopedLock lock (refsLock);
    references.clear();
    active.reset();

    const juce::String activePath = source.getProperty ("activeReference").toString();

    for (int i = 0; i < source.getNumChildren(); ++i)
    {
        auto r = source.getChild (i);
        if (! r.hasType ("Reference"))
            continue;

        auto path = r.getProperty ("path").toString();
        juce::File file (path);
        if (! file.existsAsFile())
            continue;

        const int slot = int (r.getProperty ("slot", -1));
        if (! loadReferenceIntoSlot (file, slot, error))
            continue;

        const double rs = double (r.getProperty ("regionStart", 0.0));
        const double re = double (r.getProperty ("regionEnd", -1.0));
        const float gainDb = float (double (r.getProperty ("gainDb", 0.0)));
        const int savedLoop = int (r.getProperty ("activeLoopPoint", -1));
        if (active)
            active->bpm = juce::jlimit (0.0, 300.0, double (r.getProperty ("bpm", 0.0)));

        const juce::String cueJson = r.getProperty ("cues").toString();
        if (cueJson.isNotEmpty())
        {
            if (auto parsed = juce::JSON::parse (cueJson))
            {
                if (auto* arr = parsed.getArray())
                {
                    int fallbackSlot = 0;
                    for (const auto& item : *arr)
                    {
                        if (auto* obj = item.getDynamicObject())
                        {
                            int cueSlot = fallbackSlot;
                            const juce::Identifier slotId ("slot");
                            if (obj->hasProperty (slotId))
                                cueSlot = int (obj->getProperty (slotId));
                            if (cueSlot < 0 || cueSlot >= maxReferenceCues)
                                cueSlot = fallbackSlot;
                            fallbackSlot = cueSlot + 1;

                            setReferenceCue (cueSlot,
                                             double (obj->getProperty ("seconds")),
                                             obj->getProperty ("name").toString());
                            const double loopEnd = double (obj->getProperty ("loopEnd"));
                            if (loopEnd > 0.0)
                                setReferenceCueLoopEnd (cueSlot, loopEnd);
                            if (bool (obj->getProperty ("loop")))
                                setReferenceCueLoopEnabled (cueSlot, true);
                        }
                    }
                }
            }
        }

        if (re > rs)
            setReferenceRegion (rs, re);

        const juce::String loopJson = r.getProperty ("loopPoints").toString();
        if (loopJson.isNotEmpty())
        {
            if (auto parsed = juce::JSON::parse (loopJson))
            {
                if (auto* arr = parsed.getArray())
                {
                    for (int lp = 0; lp < juce::jmin (referenceLoopPoints, arr->size()); ++lp)
                    {
                        if (auto* obj = (*arr)[lp].getDynamicObject())
                        {
                            if (bool (obj->getProperty ("set")))
                            {
                                auto& point = active->loopPoints[size_t (lp)];
                                point.set = true;
                                point.startSec = double (obj->getProperty ("start"));
                                point.endSec = double (obj->getProperty ("end"));
                            }
                        }
                    }
                }
            }
        }
        active->activeLoopPoint = savedLoop;
        active->gainDb = juce::jlimit (-18.0f, 18.0f, gainDb);
        refGainDb.store (active->gainDb);

        // Keep the stored fingerprint when available; otherwise the freshly
        // decoded audio already filled it in createReferenceFromFile.
        if (r.hasProperty ("crestDb"))
            active->crestDb = float (double (r.getProperty ("crestDb")));
        if (r.hasProperty ("stereoWidth"))
            active->stereoWidth = float (double (r.getProperty ("stereoWidth")));
        if (r.hasProperty ("correlation"))
            active->correlation = float (double (r.getProperty ("correlation")));
        if (r.hasProperty ("peakDb"))
            active->peakDb = float (double (r.getProperty ("peakDb")));

        // Restore the saved average spectrum when present; otherwise the
        // freshly decoded file already filled it in.
        {
            const auto spectrumText = r.getProperty ("spectrum").toString();
            if (spectrumText.isNotEmpty())
            {
                const auto parts = juce::StringArray::fromTokens (spectrumText, ",", "");
                if (parts.size() >= bins)
                    for (int i = 0; i < bins; ++i)
                        active->spectrum[size_t (i)] = parts[i].getFloatValue();
            }
        }

        const int selected = int (r.getProperty ("selectedCue", -1));
        if (selected >= 0 && selected < maxReferenceCues && referenceCueActive (selected))
        {
            refSelectedCue.store (selected);
            active->selectedCue = selected;
        }
        else
        {
            refSelectedCue.store (-1);
            active->selectedCue = -1;
        }

        setReferencePlaybackMode (static_cast<RefPlaybackMode> (int (r.getProperty ("playbackMode", 0))));
    }

    if (activePath.isNotEmpty())
    {
        const int savedSlot = int (source.getProperty ("activeReferenceSlot", -1));
        if (savedSlot >= 0 && savedSlot < int (references.size())
            && references[size_t (savedSlot)] != nullptr)
        {
            active = references[size_t (savedSlot)];
            refPosition = 0.0;
            resetReferenceTransport (*active);
            refRevision.fetch_add (1);
        }
        else
        {
            for (int i = 0; i < int (references.size()); ++i)
            {
                if (references[size_t (i)] != nullptr && references[size_t (i)]->path == activePath)
                {
                    active = references[size_t (i)];
                    refPosition = 0.0;
                    resetReferenceTransport (*active);
                    refRevision.fetch_add (1);
                    break;
                }
            }
        }
    }

    return true;
}

void SpectrumProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("UltimateReference");
    root.addChild (preset.createCopy(), -1, nullptr);
    root.addChild (apvts.copyState().createCopy(), -1, nullptr);
    {
        const juce::ScopedLock lock (uiLock);
        root.addChild (uiSettings.createCopy(), -1, nullptr);
    }

    const auto refs = serializeReferences();
    if (refs.hasProperty ("activeReference"))
        root.setProperty ("activeReference", refs.getProperty ("activeReference"), nullptr);
    if (refs.hasProperty ("activeReferenceSlot"))
        root.setProperty ("activeReferenceSlot", refs.getProperty ("activeReferenceSlot"), nullptr);
    for (int i = 0; i < refs.getNumChildren(); ++i)
        root.addChild (refs.getChild (i).createCopy(), -1, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, dest);
}

void SpectrumProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml (*xml);
    if (!root.hasType ("UltimateReference") && !root.hasType ("SpectrumCompare")) return; // acepta sesiones guardadas antes del renombrado

    auto p = root.getChildWithName ("Preset");
    if (p.isValid()) preset = p.createCopy();

    auto a = root.getChildWithName ("PARAMETERS");
    if (a.isValid()) apvts.replaceState (a.createCopy());

    auto u = root.getChildWithName ("UiSettings");
    {
        const juce::ScopedLock lock (uiLock);
        uiSettings = u.isValid() ? u.createCopy() : juce::ValueTree ("UiSettings");
    }

    // v0.84 (fix Match): restaurar el modo elegido; se guardaba en
    // "refMatchMode" pero nadie lo leía y el atómico arrancaba en 0 (B -> A).
    setLoudnessMatchMode (static_cast<LoudnessMatchMode> (int (getUiSetting ("refMatchMode", 0))));

    // Reference paths are stored; restoring audio is deferred to UI
    {
        juce::String restoreError;
        restoreReferences (root, restoreError);
    }
}

//==============================================================================
juce::AudioProcessorEditor* SpectrumProcessor::createEditor()
{
    return new SpectrumEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SpectrumProcessor();
}

//==============================================================================
// Helper methods
float SpectrumProcessor::param (const char* id) const
{
    // v0.84 opt CPU: acceso indexado a la tabla precargada (FNV-1a sobre el
    // contenido del id; la tabla es de solo lectura tras el ctor). Sin
    // match, camino original. Valores identicos.
    if (id != nullptr)
    {
        size_t h = 1469598103934665603ull;
        for (const unsigned char* s = (const unsigned char*) id; *s != 0; ++s)
        {
            h ^= size_t (*s);
            h *= 1099511628211ull;
        }
        size_t slot = h & (paramCache.size() - 1);
        while (true)
        {
            const auto& e = paramCache[slot];
            if (e.raw == nullptr)
                break;
            if (e.id == id)
                return e.raw->load();
            slot = (slot + 1) & (paramCache.size() - 1);
        }
    }
    if (auto* p = apvts.getRawParameterValue (id))
        return p->load();
    return 0.0f;
}

int SpectrumProcessor::choice (const char* id) const
{
    return int (std::lround (param (id)));
}

bool SpectrumProcessor::flag (const char* id) const
{
    return param (id) > 0.5f;
}


//==============================================================================
// Espectrograma (v0.44)

void SpectrumProcessor::pushSpectrogramInput (const float* l, const float* r, int n)
{
    if (n <= 0)
        return;

    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
    specFifo.prepareToWrite (n, s1, n1, s2, n2);
    const int k = n1 + n2;
    specIn.fetch_add ((unsigned long long) n, std::memory_order_relaxed);
    if (k < n)
        specOverflow.fetch_add ((unsigned) (n - k), std::memory_order_relaxed);

    std::copy (l, l + n1, specFifoL.begin() + s1); // Tier A: mismas copias por segmentos
    std::copy (r, r + n1, specFifoR.begin() + s1);
    std::copy (l + n1, l + n1 + n2, specFifoL.begin() + s2);
    std::copy (r + n1, r + n1 + n2, specFifoR.begin() + s2);
    specFifo.finishedWrite (k);
}

void SpectrumProcessor::pushPhaseInput (const float* l, const float* r, int n)
{
    if (n <= 0)
        return;

    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
    phaseFifo.prepareToWrite (n, s1, n1, s2, n2);
    const int k = n1 + n2;
    std::copy (l, l + n1, phaseFifoL.begin() + s1); // Tier A: mismas copias por segmentos
    std::copy (r, r + n1, phaseFifoR.begin() + s1);
    std::copy (l + n1, l + n1 + n2, phaseFifoL.begin() + s2);
    std::copy (r + n1, r + n1 + n2, phaseFifoR.begin() + s2);
    phaseFifo.finishedWrite (k);
}

int SpectrumProcessor::popPhaseSamples (float* outL, float* outR, int maxN)
{
    const int n = juce::jmin (phaseFifo.getNumReady(), maxN);
    if (n <= 0)
        return 0;

    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
    phaseFifo.prepareToRead (n, s1, n1, s2, n2);
    std::copy (phaseFifoL.begin() + s1, phaseFifoL.begin() + s1 + n1, outL); // Tier A: mismas copias por segmentos
    std::copy (phaseFifoR.begin() + s1, phaseFifoR.begin() + s1 + n1, outR);
    std::copy (phaseFifoL.begin() + s2, phaseFifoL.begin() + s2 + n2, outL + n1);
    std::copy (phaseFifoR.begin() + s2, phaseFifoR.begin() + s2 + n2, outR + n1);
    phaseFifo.finishedRead (n1 + n2);
    return n1 + n2;
}

void SpectrumProcessor::drainSpectrogram()
{
    const double sr = sampleRate.load();
    if (sr <= 0.0)
        return;

    // v0.84 opt CPU: sin la pestana Espectrograma a la vista no se procesan
    // columnas (nada de FFT); la FIFO se descarta. Al volver a la vista,
    // specClearPending (flanco en processBlock) limpia la historia.
    if (! spectrogramUiActive())
    {
        const int avail0 = specFifo.getNumReady();
        if (avail0 > 0)
        {
            int s1n = 0, n1n = 0, s2n = 0, n2n = 0;
            specFifo.prepareToRead (avail0, s1n, n1n, s2n, n2n);
            specFifo.finishedRead (n1n + n2n);
        }
        return;
    }

    // Un solo consumidor (hilo specThread); el lock protege 'spectrogram' frente al dibujo.
    // v0.84 (auditoria): unique_lock para soltar el lock entre tandas de
    // columnas (abajo): el panel copia el snapshot bajo el mismo lock y
    // no debe esperar un lote FFT completo (con solape 16x son cientos
    // de FFTs seguidas -> tirones de UI).
    std::unique_lock<std::mutex> lock (specLock);

    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;

    if (specClearPending.exchange (false))
    {
        // Vacia lo acumulado y borra la historia. El contador de muestras
        // perdidas empieza de cero en cada reproduccion.
        const int pending = specFifo.getNumReady();
        specFifo.prepareToRead (pending, s1, n1, s2, n2);
        specFifo.finishedRead (n1 + n2);
        spectrogram.clear();
        specOverflow.store (0, std::memory_order_relaxed);
        specIn.store (0, std::memory_order_relaxed);
        specDone.store (0, std::memory_order_relaxed);
    }

    // Configuracion del espectrograma: sus propios ajustes (no los del Analyzer).
    const int fftSize = 2048 << juce::jlimit (0, 4, choice (ParamIDs::spectrogramFFTSize));
    Spectrogram::Config c;
    c.sampleRate  = sr;
    c.fftSize     = fftSize;
    c.windowType  = juce::jlimit (0, 4, choice (ParamIDs::spectrogramFFTWindow));
    c.overlap     = 2 << juce::jlimit (0, 3, choice (ParamIDs::spectrogramFFTOverlap));
    c.channelMode = juce::jlimit (0, 2, choice (ParamIDs::spectrogramChannelMode));
    // Historia de hasta ~85 s, con tope de memoria (32 MB de columnas).
    c.maxColumns  = juce::jlimit (128, 2000, (32 * 1024 * 1024) / ((fftSize / 2) * (int) sizeof (float)));

    const bool changed = ! specHaveCfg
                      || c.sampleRate  != specCfg.sampleRate
                      || c.fftSize     != specCfg.fftSize
                      || c.windowType  != specCfg.windowType
                      || c.overlap     != specCfg.overlap
                      || c.channelMode != specCfg.channelMode
                      || c.maxColumns  != specCfg.maxColumns;
    if (changed)
    {
        spectrogram.configure (c);
        spectrogram.clear();
        specCfg = c;
        specHaveCfg = true;
    }
    // v0.84 (auditoria): el parametro es una eleccion Off/1s/2s/3s/10s/Infinite
    // pero se leia como bool (flag): cualquier valor != Off congelaba para
    // siempre. Ahora el flanco de cambio congela por la duracion elegida
    // (Infinite = hasta desactivar). Sin cambios de medicion: solo timing
    // de cuando el Spectrogram deja de apilar columnas nuevas.
    {
        const int hc = juce::jlimit (0, 5, choice (ParamIDs::spectrogramHold));
        if (hc != specHoldChoice)
        {
            specHoldChoice = hc;
            static const juce::int64 holdDurMs[6] = { 0, 1000, 2000, 3000, 10000, -1 };
            const juce::int64 nowMs = juce::Time::getMillisecondCounter();
            specHoldUntilMs = hc == 0 ? 0 : (holdDurMs[hc] < 0 ? std::numeric_limits<juce::int64>::max ()
                                                                : nowMs + holdDurMs[hc]);
        }
        const bool holdActive = hc > 0 && juce::Time::getMillisecondCounter() < specHoldUntilMs;
        spectrogram.setHold (holdActive);
    }

    const int avail = specFifo.getNumReady();
    if (avail <= 0)
        return;

    specFifo.prepareToRead (avail, s1, n1, s2, n2);
    if ((int) specScratchL.size() < specFifoSize)
    {
        specScratchL.assign ((size_t) specFifoSize, 0.0f);
        specScratchR.assign ((size_t) specFifoSize, 0.0f);
    }

    int idx = 0;
    for (int i = 0; i < n1; ++i, ++idx)
    {
        specScratchL[(size_t) idx] = specFifoL[(size_t) (s1 + i)];
        specScratchR[(size_t) idx] = specFifoR[(size_t) (s1 + i)];
    }
    for (int i = 0; i < n2; ++i, ++idx)
    {
        specScratchL[(size_t) idx] = specFifoL[(size_t) (s2 + i)];
        specScratchR[(size_t) idx] = specFifoR[(size_t) (s2 + i)];
    }
    specFifo.finishedRead (n1 + n2);
    specDone.fetch_add ((unsigned long long) (n1 + n2), std::memory_order_relaxed);

    // Trozos de exactamente 'hop' muestras: cada trozo produce una columna.
    const int hop = std::max (1, c.fftSize / c.overlap);
    int sinceYield = 0;
    for (int pos = 0; pos < idx; pos += hop)
    {
        const int len = std::min (hop, idx - pos);
        spectrogram.process (specScratchL.data() + pos, specScratchR.data() + pos, len);
        if (++sinceYield >= 16)
        {
            sinceYield = 0;
            lock.unlock();
            lock.lock();
        }
    }
}
