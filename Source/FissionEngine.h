#pragma once

// Offline Stem Fission separation (Phase 1b): runs the v1-Small ONNX pack
// (encoder + separator, static 8 s chunks @ 44.1 kHz, fp16 I/O) over a
// reference audio file and writes the four stems as float WAVs.
//
// ONNX Runtime is loaded at runtime from onnxruntime.dll sitting next to the
// plugin binary (nothing is linked; see FissionEngine.cpp). DSP host side is
// Source/StemDSP.h (verified against the pack gold vectors).

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <functional>

enum class FissionResult
{
    Ok = 0,
    Failed = 1,
    Cancelled = 2
};

struct FissionCallbacks
{
    // stage: 0 = loading model, 1 = decode/resample, 2 = separating chunks
    // (fraction = chunks done / total), 3 = writing stems.
    std::function<void (int stage, float fraction)> onProgress;
    std::function<bool ()> isCancelled;
    std::function<void (const juce::String&)> log;
};

// True when `dir` contains the four pack files of the combined v1-Small pack.
bool fissionPackComplete (const juce::File& dir);

// Downloads the v1-Small pack from Hugging Face into destDir (files whose size
// already matches are skipped; each download goes to <name>.part and is
// size-verified before being moved into place). Progress is reported as
// (receivedBytes, totalBytes, bytesPerSecond) over the whole pack.
// Returns false on failure/cancel; errorOut describes the problem.
bool downloadFissionPack (const juce::File& destDir,
                          const std::atomic<bool>& cancel,
                          const std::function<void (double, double, double)>& onProgress,
                          const std::function<void (const juce::String&)>& logFn,
                          juce::String& errorOut);

// Directory containing UltimateReference's own binary (the .vst3 module dir
// on Windows, where onnxruntime.dll is bundled). Empty if undetectable.
juce::File fissionModuleDir();

// Runs separation of refFile into outDir (created as needed) writing
// drums.wav, bass.wav, other.wav, vocals.wav (float32 stereo at the
// reference sample rate, trimmed/padded to the reference length).
// errorOut receives a human-readable message on Failed.
FissionResult runFissionSeparation (const juce::File& refFile, const juce::File& packDir,
                                    const juce::File& outDir, juce::String& errorOut,
                                    const FissionCallbacks& callbacks);
