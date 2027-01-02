#include "FissionEngine.h"
#include "StemDSP.h"

#include <onnxruntime_cxx_api.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

// ONNX Runtime is loaded at runtime (ORT_API_MANUAL_INIT is defined by CMake
// for this target): the VST3 must not link onnxruntime.dll at load time,
// because Windows resolves a plugin DLL's dependencies from the host's folder
// (next to FL64.exe) and another plugin's ORT copy could clash with ours.

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

namespace
{

// ---- runtime loader (same pattern as StemSplitter's OrtLoader, MIT) ----
std::mutex loaderMutex;
bool ortLoaded = false;
juce::String ortLastError;
juce::File ortLoadedPath;
void* ortHandle = nullptr;

using GetApiBaseFn = const OrtApiBase* (ORT_API_CALL*) ();

void* findSymbol (void* handle, const char* name)
{
   #if JUCE_WINDOWS
    return reinterpret_cast<void*> (GetProcAddress (static_cast<HMODULE> (handle), name));
   #else
    return dlsym (handle, name);
   #endif
}

GetApiBaseFn openLibrary (const juce::File& file, void*& handleOut)
{
   #if JUCE_WINDOWS
    // LOAD_WITH_ALTERED_SEARCH_PATH lets onnxruntime.dll find DirectML.dll
    // in its own folder rather than in the host's.
    void* handle = LoadLibraryExW (file.getFullPathName().toWideCharPointer(),
                                   nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
   #else
    void* handle = dlopen (file.getFullPathName().toRawUTF8(), RTLD_NOW | RTLD_LOCAL);
   #endif
    if (handle == nullptr)
        return nullptr;
    handleOut = handle;
    return reinterpret_cast<GetApiBaseFn> (findSymbol (handle, "OrtGetApiBase"));
}

juce::Array<juce::File> ortSearchFolders (const juce::File& packDir)
{
    juce::Array<juce::File> folders;
    const auto envDir = juce::SystemStats::getEnvironmentVariable ("ULTIMATE_REFERENCE_ORT_DIR", {});
    if (envDir.isNotEmpty())
        folders.add (juce::File (envDir));
    const auto modDir = fissionModuleDir();
    if (modDir.isDirectory())
        folders.add (modDir);
    if (packDir.isDirectory())
    {
        folders.add (packDir);
        folders.add (packDir.getParentDirectory());
    }
    folders.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory());
    return folders;
}

bool ensureOrtLoaded (const juce::File& packDir, juce::String& error)
{
    std::lock_guard<std::mutex> lock (loaderMutex);
    if (ortLoaded)
        return true;

    juce::StringArray tried;
    for (auto& folder : ortSearchFolders (packDir))
    {
       #if JUCE_WINDOWS
        const juce::StringArray names { "onnxruntime.dll" };
       #elif JUCE_MAC
        const juce::StringArray names { "libonnxruntime.dylib" };
       #else
        const juce::StringArray names { "libonnxruntime.so", "libonnxruntime.so.1" };
       #endif
        for (auto& name : names)
        {
            auto file = folder.getChildFile (name);
            if (! file.existsAsFile())
                continue;
            tried.add (file.getFullPathName());
            void* handle = nullptr;
            auto getApiBase = openLibrary (file, handle);
            if (getApiBase == nullptr)
                continue;
            const OrtApi* api = getApiBase()->GetApi (ORT_API_VERSION);
            if (api == nullptr)
            {
                ortLastError = "ONNX Runtime en " + file.getFullPathName()
                             + " es demasiado viejo (API necesaria "
                             + juce::String (ORT_API_VERSION) + ", encontrada "
                             + juce::String (getApiBase()->GetVersionString()) + ").";
                continue;
            }
            Ort::InitApi (api);
            ortLoaded = true;
            ortLoadedPath = file;
            ortHandle = handle;
            return true;
        }
    }

    if (ortLastError.isEmpty())
    {
        ortLastError = "No se encontro onnxruntime.dll junto al plugin "
                       "(carpeta del modulo VST3). El paquete distribuido debe incluirlo.";
        if (! tried.isEmpty())
            ortLastError << " Probado: " << tried.joinIntoString (", ");
    }
    error = ortLastError;
    return false;
}

// ---- session loading -------------------------------------------------------
struct Sessions
{
    Ort::Env env { ORT_LOGGING_LEVEL_WARNING, "UltimateReferenceFission" };
    std::unique_ptr<Ort::Session> encoder, separator;
    juce::String encIn, encOut, sepSpecIn, sepFeatIn, sepOut;
    bool directml = false;
};

std::unique_ptr<Ort::Session> makeSession (Ort::Env& env, const juce::File& file, Ort::SessionOptions& opts)
{
   #if JUCE_WINDOWS
    return std::make_unique<Ort::Session> (env, file.getFullPathName().toWideCharPointer(), opts);
   #else
    return std::make_unique<Ort::Session> (env, file.getFullPathName().toRawUTF8(), opts);
   #endif
}

std::unique_ptr<Ort::Session> loadSession (Ort::Env& env, const juce::File& file, bool tryDml,
                                           bool& usedDml, const FissionCallbacks& cb)
{
    auto makeOpts = [&] (bool withDml)
    {
        Ort::SessionOptions opts;
        // Con DirectML se desactiva la optimizacion de grafo: la fusion en
        // nodos DML (DmlFusedNode_*) cuelga la GPU en algunas iGPU AMD
        // (DXGI_ERROR_DEVICE_HUNG / TDR del driver). En CPU es segura.
        opts.SetGraphOptimizationLevel (withDml ? GraphOptimizationLevel::ORT_DISABLE_ALL
                                                : GraphOptimizationLevel::ORT_ENABLE_ALL);
        if (withDml)
        {
            opts.DisableMemPattern();
            opts.SetExecutionMode (ExecutionMode::ORT_SEQUENTIAL);
            opts.AppendExecutionProvider ("DML", {});
        }
        return opts;
    };

    if (tryDml)
    {
       #if JUCE_WINDOWS
        try
        {
            auto opts = makeOpts (true);
            auto session = makeSession (env, file, opts);
            usedDml = true;
            if (cb.log)
                cb.log ("fission: sesion con DirectML: " + file.getFileName());
            return session;
        }
        catch (const Ort::Exception& e)
        {
            if (cb.log)
                cb.log (juce::String ("fission: DirectML fallo (") + e.what() + "), reintentando en CPU");
        }
       #endif
    }

    usedDml = false;
    if (cb.log)
        cb.log ("fission: sesion en CPU: " + file.getFileName());
    auto opts = makeOpts (false);
    return makeSession (env, file, opts);
}

std::vector<Ort::Float16_t> toFp16 (const float* data, size_t count)
{
    std::vector<Ort::Float16_t> out;
    out.resize (count);
    for (size_t i = 0; i < count; ++i)
        out[i] = Ort::Float16_t (data[i]);
    return out;
}

constexpr int kChunk = 352800;       // 8 s @ 44.1 kHz
constexpr int kHop = 176400;         // overlap 2 (medium quality)
constexpr int kFade = 35280;         // CHUNK / 10
constexpr int kFrames = 801;         // separator STFT frames for a full chunk
constexpr int kBins = 1025;
constexpr int kMelFrames = 800;
constexpr int kMelLen = 192000;      // mono 24 kHz samples in a full chunk
const char* kStemNames[4] = { "drums", "bass", "other", "vocals" }; // manifest order

} // namespace

bool fissionPackComplete (const juce::File& dir)
{
    return dir.isDirectory()
        && dir.getChildFile ("encoder.onnx").existsAsFile()
        && dir.getChildFile ("encoder.onnx.data").existsAsFile()
        && dir.getChildFile ("separator.onnx").existsAsFile()
        && dir.getChildFile ("separator.onnx.data").existsAsFile();
}

juce::File fissionModuleDir()
{
   #if JUCE_WINDOWS
    HMODULE mod = nullptr;
    if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR> (&fissionModuleDir), &mod)
        && mod != nullptr)
    {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW (mod, buf, MAX_PATH);
        if (n > 0)
            return juce::File (juce::String (buf, int (n))).getParentDirectory();
    }
   #endif
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
}

FissionResult runFissionSeparationImpl (const juce::File& refFile, const juce::File& packDir,
                                        const juce::File& outDir, juce::String& errorOut,
                                        const FissionCallbacks& cb, bool allowDml,
                                        bool& dmlRuntimeFailed)
{
    errorOut.clear();
    if (allowDml && juce::SystemStats::getEnvironmentVariable ("ULTIMATE_REFERENCE_FORCE_CPU", {}).isNotEmpty())
        allowDml = false;
    bool usedDirectml = false;
    auto cancelled = [&] { return cb.isCancelled && cb.isCancelled(); };
    auto progress = [&] (int stage, float frac) { if (cb.onProgress) cb.onProgress (stage, frac); };
    auto log = [&] (const juce::String& m) { if (cb.log) cb.log (m); };

    try
    {
        progress (0, 0.0f);
        if (! ensureOrtLoaded (packDir, errorOut))
            return FissionResult::Failed;
        log ("fission: ORT en " + ortLoadedPath.getFullPathName());
        if (! fissionPackComplete (packDir))
        {
            errorOut = "El pack de Fission no esta completo en " + packDir.getFullPathName()
                     + " (faltan encoder.onnx/.data o separator.onnx/.data).";
            return FissionResult::Failed;
        }

        Sessions sessions;
        bool dmlEnc = false, dmlSep = false;
        sessions.encoder = loadSession (sessions.env, packDir.getChildFile ("encoder.onnx"), allowDml, dmlEnc, cb);
        sessions.separator = loadSession (sessions.env, packDir.getChildFile ("separator.onnx"), allowDml, dmlSep, cb);
        sessions.directml = dmlEnc || dmlSep;
        usedDirectml = sessions.directml;
        log (juce::String ("fission: modelo cargado (DirectML=") + (sessions.directml ? "si" : "no") + ")");
        {
            auto alloc = Ort::AllocatorWithDefaultOptions {};
            if (sessions.encoder->GetInputCount() < 1 || sessions.separator->GetInputCount() < 2
                || sessions.encoder->GetOutputCount() < 1 || sessions.separator->GetOutputCount() < 1)
            {
                errorOut = "Grafos ONNX inesperados (entradas/salidas encoder/separator no coinciden con el pack v1-Small).";
                return FissionResult::Failed;
            }
            sessions.encIn = sessions.encoder->GetInputNameAllocated (0, alloc).get();
            sessions.encOut = sessions.encoder->GetOutputNameAllocated (0, alloc).get();
            sessions.sepSpecIn = sessions.separator->GetInputNameAllocated (0, alloc).get();
            sessions.sepFeatIn = sessions.separator->GetInputNameAllocated (1, alloc).get();
            sessions.sepOut = sessions.separator->GetOutputNameAllocated (0, alloc).get();
        }

        // ---- decode reference (sequential single read, like the 1a.1 alignment)
        progress (1, 0.0f);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (refFile));
        if (reader == nullptr || reader->numChannels <= 0 || reader->sampleRate <= 0)
        {
            errorOut = "No se pudo decodificar la referencia: " + refFile.getFullPathName();
            return FissionResult::Failed;
        }
        const int hostSr = int (std::lround (reader->sampleRate));
        const juce::int64 len64 = reader->lengthInSamples;
        if (len64 <= 0 || len64 > (juce::int64 (1) << 27))
        {
            errorOut = "Largo de referencia fuera de rango para separar (" + juce::String (len64) + " samples).";
            return FissionResult::Failed;
        }
        const int len = int (len64);
        const int chUse = juce::jmin (2, int (reader->numChannels));
        juce::AudioBuffer<float> tmp (chUse, len);
        if (! reader->read (&tmp, 0, len, 0, true, true))
        {
            errorOut = "Fallo la lectura de audio de la referencia.";
            return FissionResult::Failed;
        }
        reader.reset();
        std::vector<float> mixL (tmp.getReadPointer (0), tmp.getReadPointer (0) + len);
        std::vector<float> mixR;
        if (chUse > 1)
            mixR.assign (tmp.getReadPointer (1), tmp.getReadPointer (1) + len);
        else
            mixR = mixL; // mono: duplicar (pipeline.py expande a 2 canales)
        tmp.clear();
        tmp.setSize (1, 0);

        // ---- resample host -> 44.1 kHz (torchaudio sinc kaiser w64 r0.95 b14.77)
        std::vector<float> inL = mixL, inR = mixR;
        if (hostSr != 44100)
        {
            if (cancelled())
                return FissionResult::Cancelled;
            inL = stemdsp::resampleTorchaudio (mixL.data(), len, hostSr, 44100, 64, 0.95, true, 14.77);
            inR = stemdsp::resampleTorchaudio (mixR.data(), len, hostSr, 44100, 64, 0.95, true, 14.77);
        }
        const int len44 = int (inL.size());
        log (juce::String::formatted ("fission: ref sr=%d len=%d -> 44.1k len=%d", hostSr, len, len44));

        // ---- overlap-add over the (edge-reflect-padded) song
        const int pad = len44 > 2 * kHop ? kHop : 0;
        const int paddedLen = len44 + 2 * pad;
        const std::vector<float> padL = pad > 0 ? stemdsp::padReflect (inL.data(), len44, pad, pad) : inL;
        const std::vector<float> padR = pad > 0 ? stemdsp::padReflect (inR.data(), len44, pad, pad) : inR;

        std::vector<float> total (size_t (4 * 2) * size_t (paddedLen), 0.0f);
        std::vector<float> weight (size_t (paddedLen), 0.0f);

        int numChunks = 0;
        for (int s0 = 0; s0 < pad + len44; s0 += kHop)
            ++numChunks;
        if (numChunks <= 0)
            numChunks = 1;
        log ("fission: chunks=" + juce::String (numChunks));

        Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
        Ort::RunOptions runOpts;
        int chunkIdx = 0;

        std::vector<float> chunkL, chunkR, monoMean, mono24, mel, maskedReL, maskedReR, maskedImL, maskedImR, estL, estR;

        for (int start = 0; start < pad + len44; start += kHop, ++chunkIdx)
        {
            if (cancelled())
                return FissionResult::Cancelled;
            const int chunkLen = juce::jmin (kChunk, paddedLen - start);

            chunkL.assign (size_t (kChunk), 0.0f);
            chunkR.assign (size_t (kChunk), 0.0f);
            for (int i = 0; i < chunkLen; ++i)
            {
                chunkL[size_t (i)] = padL[size_t (start + i)];
                chunkR[size_t (i)] = padR[size_t (start + i)];
            }
            if (chunkLen < kChunk)
            {
                // Right-pad to a full static chunk (pipeline.py _separate_chunk).
                if (chunkLen > kChunk / 2 && chunkLen > 1)
                {
                    const auto pl = stemdsp::padReflect (chunkL.data(), chunkLen, 0, kChunk - chunkLen);
                    const auto pr = stemdsp::padReflect (chunkR.data(), chunkLen, 0, kChunk - chunkLen);
                    chunkL = pl;
                    chunkR = pr;
                }
                // else constant zero padding (already zero-filled)
            }

            // encoder: mean downmix -> 24 kHz (torchaudio defaults) -> log-mel
            monoMean.resize (size_t (kChunk));
            for (int i = 0; i < kChunk; ++i)
                monoMean[size_t (i)] = 0.5f * (chunkL[size_t (i)] + chunkR[size_t (i)]);
            mono24 = stemdsp::resampleTorchaudio (monoMean.data(), kChunk, 44100, 24000, 6, 0.99, false, 0.0);
            if (int (mono24.size()) != kMelLen)
                mono24.resize (size_t (kMelLen), 0.0f);
            int melFrames = 0;
            mel = stemdsp::logMelSpectrogram (mono24.data(), kMelLen, melFrames);
            if (int (mel.size()) != kMelFrames * 128)
                mel.resize (size_t (kMelFrames * 128), 0.0f);

            std::vector<Ort::Float16_t> mel16 = toFp16 (mel.data(), mel.size());
            const int64_t melShape[4] = { 1, 1, kMelFrames, 128 };
            Ort::Value melValue = Ort::Value::CreateTensor<Ort::Float16_t> (memInfo, mel16.data(), mel16.size(), melShape, 4);
            const char* encInputs[] = { sessions.encIn.toRawUTF8() };
            const char* encOutputs[] = { sessions.encOut.toRawUTF8() };
            if (chunkIdx == 0)
                log ("fission: chunk 0 encoder run...");
            auto features = sessions.encoder->Run (runOpts, encInputs, &melValue, 1, encOutputs, 1);
            if (features.empty())
            {
                errorOut = "El encoder ONNX no devolvio features.";
                return FissionResult::Failed;
            }
            if (chunkIdx == 0)
            {
                const auto& ti = features[0].GetTensorTypeAndShapeInfo();
                juce::String dims;
                for (auto d : ti.GetShape())
                    dims += (dims.isEmpty() ? juce::String() : juce::String ("x")) + juce::String (d);
                log ("fission: chunk 0 encoder out type=" + juce::String (int (ti.GetElementType()))
                     + " shape=" + dims + " elems=" + juce::String (ti.GetElementCount()));
            }

            // separator: STFT packing [ReL, ImL, ReR, ImR] (see StemDSP.h note)
            const auto spec = stemdsp::separatorSTFT (chunkL.data(), chunkR.data(), kChunk);
            std::vector<Ort::Float16_t> spec16 = toFp16 (spec.planes.data(), spec.planes.size());
            const int64_t specShape[4] = { 1, 4, kFrames, kBins };
            Ort::Value specValue = Ort::Value::CreateTensor<Ort::Float16_t> (memInfo, spec16.data(), spec16.size(), specShape, 4);
            const char* sepInputs[] = { sessions.sepSpecIn.toRawUTF8(), sessions.sepFeatIn.toRawUTF8() };
            Ort::Value sepValues[2];
            sepValues[0] = std::move (specValue);
            sepValues[1] = std::move (features[0]);
            const char* sepOutputs[] = { sessions.sepOut.toRawUTF8() };
            auto masks = sessions.separator->Run (runOpts, sepInputs, sepValues, 2, sepOutputs, 1);
            if (masks.empty())
            {
                errorOut = "El separador ONNX no devolvio mascaras.";
                return FissionResult::Failed;
            }
            const size_t planeSize = size_t (kFrames * kBins);
            const auto& maskInfo = masks[0].GetTensorTypeAndShapeInfo();
            if (maskInfo.GetElementCount() != 16 * planeSize)
            {
                errorOut = "Salida de mascaras inesperada (se esperaban 16 planos de 801x1025, llegaron "
                         + juce::String (maskInfo.GetElementCount()) + " elementos).";
                return FissionResult::Failed;
            }
            // Las mascaras pueden venir en fp16 o fp32 segun el pack/provider:
            // se convierten a float una sola vez y el masking lee de ahi.
            std::vector<float> maskF;
            maskF.resize (16 * planeSize);
            if (maskInfo.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16)
            {
                const auto* md = masks[0].GetTensorData<Ort::Float16_t>();
                for (size_t i = 0; i < maskF.size(); ++i)
                    maskF[i] = md[i].ToFloat();
            }
            else if (maskInfo.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
            {
                const auto* md = masks[0].GetTensorData<float>();
                std::copy (md, md + maskF.size(), maskF.begin());
            }
            else
            {
                errorOut = "Tipo de salida de mascaras inesperado (elementType="
                         + juce::String (int (maskInfo.GetElementType())) + ").";
                return FissionResult::Failed;
            }
            if (chunkIdx == 0)
                log ("fission: chunk 0 mascaras ok (type=" + juce::String (int (maskInfo.GetElementType())) + ")");

            // window for this chunk (linear fades except at the song edges)
            std::vector<float> win (size_t (chunkLen), 1.0f);
            if (start != 0)
            {
                const int nf = juce::jmin (kFade, chunkLen);
                for (int i = 0; i < nf; ++i)
                    win[size_t (i)] = float (i) / float (kFade - 1);
            }
            if (start + chunkLen != paddedLen)
            {
                const int pos0 = juce::jmax (0, chunkLen - kFade);
                for (int i = pos0; i < chunkLen; ++i)
                    win[size_t (i)] = 1.0f - float (i - pos0) / float (kFade - 1);
            }

            const size_t stride = planeSize;
            maskedReL.resize (planeSize);
            maskedReR.resize (planeSize);
            maskedImL.resize (planeSize);
            maskedImR.resize (planeSize);
            estL.resize (size_t (kChunk));
            estR.resize (size_t (kChunk));

            const float* mixReL = spec.planes.data();
            const float* mixImL = spec.planes.data() + stride;
            const float* mixReR = spec.planes.data() + 2 * stride;
            const float* mixImR = spec.planes.data() + 3 * stride;

            for (int s = 0; s < 4; ++s)
            {
                // mask planes: ri*8 + stem*2 + ch  (Re masks 0..7, Im masks 8..15);
                // fp16 planes are converted on the fly in the multiply loop.
                auto planeF = [&] (size_t p, size_t i) { return maskF[p * planeSize + i]; };
                for (size_t i = 0; i < planeSize; ++i)
                {
                    const float aL = planeF (size_t (s * 2 + 0), i), bL = planeF (size_t (8 + s * 2 + 0), i);
                    const float aR = planeF (size_t (s * 2 + 1), i), bR = planeF (size_t (8 + s * 2 + 1), i);
                    maskedReL[i] = aL * mixReL[i] - bL * mixImL[i];
                    maskedImL[i] = aL * mixImL[i] + bL * mixReL[i];
                    maskedReR[i] = aR * mixReR[i] - bR * mixImR[i];
                    maskedImR[i] = aR * mixImR[i] + bR * mixReR[i];
                }
                stemdsp::separatorISTFT (maskedReL.data(), maskedReR.data(), maskedImL.data(), maskedImR.data(),
                                         kFrames, kChunk, estL.data(), estR.data());
                float* dstL = total.data() + (size_t (s * 2 + 0) * size_t (paddedLen)) + size_t (start);
                float* dstR = total.data() + (size_t (s * 2 + 1) * size_t (paddedLen)) + size_t (start);
                for (int i = 0; i < chunkLen; ++i)
                {
                    dstL[size_t (i)] += win[size_t (i)] * estL[size_t (i)];
                    dstR[size_t (i)] += win[size_t (i)] * estR[size_t (i)];
                }
            }
            for (int i = 0; i < chunkLen; ++i)
                weight[size_t (start + i)] += win[size_t (i)];

            log ("fission: chunk " + juce::String (chunkIdx + 1) + "/" + juce::String (numChunks) + " ok");

            progress (2, float (chunkIdx + 1) / float (numChunks));
        }

        // ---- normalize, crop, diagnostic: sum(stems) vs mixture at 44.1 kHz
        std::vector<std::vector<float>> stems44 (8, std::vector<float> (size_t (len44), 0.0f));
        double errSq = 0.0, mixSq = 0.0;
        for (int i = 0; i < len44; ++i)
        {
            const float w = weight[size_t (pad + i)];
            const float inv = w > 1e-9f ? 1.0f / w : 0.0f;
            float sumL = 0.0f, sumR = 0.0f;
            for (int c = 0; c < 8; ++c)
            {
                const float v = total[size_t (c) * size_t (paddedLen) + size_t (pad + i)] * inv;
                stems44[size_t (c)][size_t (i)] = v;
                if ((c & 1) == 0)
                    sumL += v;
                else
                    sumR += v;
            }
            const double dL = double (sumL - inL[size_t (i)]);
            const double dR = double (sumR - inR[size_t (i)]);
            errSq += dL * dL + dR * dR;
            mixSq += double (inL[size_t (i)]) * double (inL[size_t (i)])
                   + double (inR[size_t (i)]) * double (inR[size_t (i)]);
        }
        total.clear();
        total.shrink_to_fit();
        log (juce::String::formatted ("fission: sum(stems) vs mezcla relRMSE=%.4f",
                                      mixSq > 0.0 ? std::sqrt (errSq / mixSq) : 0.0));
        if (cancelled())
            return FissionResult::Cancelled;

        // free the padded mixture before resampling back
        inL.clear(); inL.shrink_to_fit();
        inR.clear(); inR.shrink_to_fit();

        // ---- resample back to host SR and write WAVs
        progress (3, 0.0f);
        outDir.createDirectory();
        long long nonFinite = 0;
        for (int s = 0; s < 4; ++s)
        {
            if (cancelled())
                return FissionResult::Cancelled;
            std::vector<float> outL, outR;
            if (hostSr != 44100)
            {
                outL = stemdsp::resampleTorchaudio (stems44[size_t (s * 2 + 0)].data(), len44, 44100, hostSr, 64, 0.95, true, 14.77);
                outR = stemdsp::resampleTorchaudio (stems44[size_t (s * 2 + 1)].data(), len44, 44100, hostSr, 64, 0.95, true, 14.77);
            }
            else
            {
                outL = stems44[size_t (s * 2 + 0)];
                outR = stems44[size_t (s * 2 + 1)];
            }
            stems44[size_t (s * 2 + 0)].clear(); stems44[size_t (s * 2 + 0)].shrink_to_fit();
            stems44[size_t (s * 2 + 1)].clear(); stems44[size_t (s * 2 + 1)].shrink_to_fit();

            juce::AudioBuffer<float> buf (2, len);
            float* pl = buf.getWritePointer (0);
            float* pr = buf.getWritePointer (1);
            const int nL = juce::jmin (len, int (outL.size()));
            const int nR = juce::jmin (len, int (outR.size()));
            for (int i = 0; i < nL; ++i)
            {
                float v = outL[size_t (i)];
                if (! std::isfinite (v)) { v = 0.0f; ++nonFinite; }
                pl[i] = v;
            }
            for (int i = 0; i < nR; ++i)
            {
                float v = outR[size_t (i)];
                if (! std::isfinite (v)) { v = 0.0f; ++nonFinite; }
                pr[i] = v;
            }
            outL.clear(); outL.shrink_to_fit();
            outR.clear(); outR.shrink_to_fit();

            const juce::File file = outDir.getChildFile (juce::String (kStemNames[s]) + ".wav");
            bool written = false;
            if (auto* wavFormat = fm.findFormatForFileExtension ("wav"))
            {
                auto outStream = file.createOutputStream();
                if (outStream != nullptr)
                {
                    std::unique_ptr<juce::AudioFormatWriter> writer (
                        wavFormat->createWriterFor (outStream.get(), double (hostSr), 2, 32, {}, 0));
                    if (writer != nullptr)
                    {
                        outStream.release(); // ownership passes to the writer
                        written = writer->writeFromAudioSampleBuffer (buf, 0, len);
                    }
                }
            }
            if (! written)
            {
                errorOut = "No se pudo escribir " + file.getFullPathName();
                return FissionResult::Failed;
            }
            progress (3, float (s + 1) / 4.0f);
        }
        if (nonFinite > 0)
            log ("fission: samples no finitos saneados: " + juce::String (nonFinite));
        log ("fission: listo -> " + outDir.getFullPathName());
        progress (3, 1.0f);
        return FissionResult::Ok;
    }
    catch (const Ort::Exception& e)
    {
        errorOut = juce::String ("ONNX Runtime: ") + e.what();
        if (usedDirectml)
            dmlRuntimeFailed = true;
        return FissionResult::Failed;
    }
    catch (const std::bad_alloc&)
    {
        errorOut = "Sin memoria suficiente para separar esta referencia.";
        return FissionResult::Failed;
    }
    catch (const std::exception& e)
    {
        errorOut = e.what();
        return FissionResult::Failed;
    }
    catch (...)
    {
        errorOut = "Error desconocido separando con Fission.";
        return FissionResult::Failed;
    }
}

FissionResult runFissionSeparation (const juce::File& refFile, const juce::File& packDir,
                                    const juce::File& outDir, juce::String& errorOut,
                                    const FissionCallbacks& cb)
{
    bool dmlRuntimeFailed = false;
    auto res = runFissionSeparationImpl (refFile, packDir, outDir, errorOut, cb, true, dmlRuntimeFailed);
    if (res == FissionResult::Failed && dmlRuntimeFailed)
    {
        // DirectML puede fallar en runtime (nodos fusionados que cuelgan la
        // GPU en ciertas iGPUs): se reintenta la separacion completa en CPU.
        if (cb.log)
            cb.log ("fission: DirectML fallo en ejecucion; reintentando la separacion en CPU");
        errorOut.clear();
        bool ignored = false;
        res = runFissionSeparationImpl (refFile, packDir, outDir, errorOut, cb, false, ignored);
    }
    return res;
}

//==============================================================================
bool downloadFissionPack (const juce::File& destDir,
                          const std::atomic<bool>& cancel,
                          const std::function<void (double, double, double)>& onProgress,
                          const std::function<void (const juce::String&)>& logFn,
                          juce::String& errorOut)
{
    errorOut.clear();
    struct PackItem { const char* name; juce::int64 size; };
    // El archivo grande primero: el progreso ya es util desde el arranque.
    static const PackItem items[] = {
        { "encoder.onnx.data", 807012864 },
        { "separator.onnx.data", 81019648 },
        { "encoder.onnx", 616954 },
        { "separator.onnx", 673782 },
    };
    double totalAll = 0.0;
    for (auto& it : items)
        totalAll += double (it.size);

    destDir.createDirectory();
    if (! destDir.isDirectory())
    {
        errorOut = "No se pudo crear la carpeta del motor IA: " + destDir.getFullPathName();
        return false;
    }

    // Lo ya descargado completo cuenta como recibido. Los .part parciales de
    // intentos anteriores se continuan con Range (resume) mas abajo.
    double receivedAll = 0.0;
    for (auto& it : items)
    {
        const auto f = destDir.getChildFile (it.name);
        if (f.existsAsFile() && f.getSize() == it.size)
            receivedAll += double (it.size);
    }

    double speed = 0.0;
    double lastReportMs = juce::Time::getMillisecondCounterHiRes();
    double lastReportBytes = receivedAll;
    auto report = [&] (bool force)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double dt = (now - lastReportMs) / 1000.0;
        if (! force && dt < 0.25)
            return;
        if (dt > 0.001)
        {
            const double inst = (receivedAll - lastReportBytes) / dt;
            speed = speed <= 0.0 ? inst : 0.6 * speed + 0.4 * inst;
        }
        lastReportMs = now;
        lastReportBytes = receivedAll;
        if (onProgress != nullptr)
            onProgress (receivedAll, totalAll, speed);
    };
    report (true);

    static const char* kBaseUrl = "https://huggingface.co/johannhartmann/stem-fission-onnx/resolve/main/v1-small-fp16/";

    for (auto& it : items)
    {
        const auto dest = destDir.getChildFile (it.name);
        if (dest.existsAsFile() && dest.getSize() == it.size)
            continue;
        if (cancel.load())
        {
            errorOut = "Descarga del motor IA cancelada.";
            return false;
        }

        const auto part = juce::File (dest.getFullPathName() + ".part");
        juce::int64 already = part.existsAsFile() ? part.getSize() : 0;
        if (already >= it.size)
        {
            part.deleteFile(); // basura (mas grande que el archivo real)
            already = 0;
        }

        if (logFn != nullptr)
            logFn ("ai-dl: " + juce::String (it.name) + " <- " + kBaseUrl + it.name
                   + (already > 0 ? " (continuando desde " + juce::String (already) + " bytes)" : juce::String()));

        juce::String extraHeaders = "User-Agent: UltimateReference/0.84\r\n";
        if (already > 0)
            extraHeaders += "Range: bytes=" + juce::String (already) + "-\r\n";

        juce::WebInputStream stream (juce::URL (juce::String (kBaseUrl) + it.name), false);
        stream.withConnectionTimeout (30000).withNumRedirectsToFollow (10)
              .withExtraHeaders (extraHeaders);
        if (! stream.connect (nullptr) || stream.isError())
        {
            errorOut = "No se pudo conectar a Hugging Face para descargar " + juce::String (it.name)
                     + ". Revisa tu conexion a internet e intentalo de nuevo.";
            return false;
        }
        const int code = stream.getStatusCode();
        const bool resumed = code == 206 && already > 0;
        if (! resumed && code != 200)
        {
            errorOut = "Hugging Face respondio " + juce::String (code) + " al descargar "
                     + juce::String (it.name) + ". Intentalo de nuevo mas tarde.";
            return false;
        }
        if (! resumed)
            already = 0; // el servidor ignoro el Range (o no lo pedimos): desde cero
        else
            receivedAll += double (already);

        // OJO (bug historico): JUCE 8 FileOutputStream::write devuelve bool,
        // no un conteo; por eso aca se escribe con stdio y semantica de fwrite.
#if JUCE_WINDOWS
        std::FILE* fp = ::_wfopen (part.getFullPathName().toWideCharPointer(), resumed ? L"ab" : L"wb");
#else
        std::FILE* fp = std::fopen (part.getFullPathName().toRawUTF8(), resumed ? "ab" : "wb");
#endif
        if (fp == nullptr)
        {
            errorOut = "No se pudo abrir el archivo temporal al descargar " + juce::String (it.name)
                     + " (" + juce::String (std::strerror (errno)) + ").";
            return false;
        }
        std::setvbuf (fp, nullptr, _IOFBF, 1 << 18);

        juce::int64 written = already;
        bool writeFailed = false;
        char buffer[1 << 17];
        while (! stream.isExhausted())
        {
            if (cancel.load())
            {
                std::fclose (fp);
                errorOut = "Descarga del motor IA cancelada.";
                return false;
            }
            const int n = stream.read (buffer, int (sizeof (buffer)));
            if (n <= 0)
                break;

            // fwrite completo con reintentos cortos (bloqueos transitorios del
            // antivirus al escribir archivos grandes son habituales).
            size_t off = 0;
            int retries = 0;
            while (off < size_t (n))
            {
                const size_t w = std::fwrite (buffer + off, 1, size_t (n) - off, fp);
                if (w > 0)
                {
                    off += w;
                    retries = 0;
                    continue;
                }
                if (++retries > 12 || cancel.load())
                {
                    writeFailed = true;
                    break;
                }
                std::clearerr (fp);
                juce::Thread::sleep (150);
            }
            if (writeFailed)
                break;

            written += n;
            receivedAll += double (n);
            report (false);
        }
        const int savedErrno = errno;
        const int closeRc = std::fclose (fp);

        if (writeFailed)
        {
            errorOut = "Se corto la escritura de " + juce::String (it.name) + " a mitad de la descarga ("
                     + juce::String (written / 1048576) + " MB). Lo descargado quedo guardado: "
                     + "al reintentar, la descarga continua desde ahi. Detalle: "
                     + juce::String (std::strerror (savedErrno)) + ".";
            if (logFn != nullptr)
                logFn ("ai-dl: write failed " + juce::String (it.name) + " written=" + juce::String (written)
                       + " partSize=" + juce::String (part.getSize()) + " err=" + juce::String (std::strerror (savedErrno)));
            return false;
        }
        if (closeRc == EOF)
        {
            errorOut = "No se pudo cerrar el archivo al descargar " + juce::String (it.name)
                     + " (" + juce::String (std::strerror (savedErrno)) + "). Reintenta la descarga.";
            return false;
        }

        const juce::int64 actual = part.getSize();
        if (actual != it.size)
        {
            if (actual > it.size)
                part.deleteFile();
            errorOut = "Descarga incompleta de " + juce::String (it.name) + " (recibidos "
                     + juce::String (actual) + " de " + juce::String (it.size)
                     + " bytes). Revisa tu conexion e intentalo de nuevo: "
                     + "la descarga continua desde donde corto.";
            return false;
        }
        if (! part.moveFileTo (dest))
        {
            errorOut = "No se pudo guardar " + juce::String (it.name) + " en " + destDir.getFullPathName() + ".";
            return false;
        }
        if (logFn != nullptr)
            logFn ("ai-dl: ok " + juce::String (it.name) + " (" + juce::String (actual) + " bytes)");
        report (true);
    }

    report (true);
    return true;
}
