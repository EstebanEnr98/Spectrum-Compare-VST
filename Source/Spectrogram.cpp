#include "Spectrogram.h"
#include <algorithm>

void Spectrogram::prepare (double sampleRate)
{
    cfg.sampleRate = sampleRate;
    analyzer.prepare (sampleRate);
    columns.assign ((size_t) std::max (16, cfg.maxColumns), std::vector<float>());
    head = count = 0;
}

void Spectrogram::configure (const Config& c)
{
    cfg = c;
    if (cfg.sampleRate > 0.0) analyzer.prepare (cfg.sampleRate);

    FftAnalyzer::Config fc;
    fc.sampleRate  = cfg.sampleRate;
    fc.fftSize     = cfg.fftSize;
    fc.windowType  = cfg.windowType;
    fc.overlap     = cfg.overlap;
    fc.channelMode = cfg.channelMode;
    fc.numBars     = 3;
    fc.tiltSlope   = 0.0f;
    fc.releaseMs   = 1.0f;
    fc.storePeak   = false;
    analyzer.configure (fc);

    const size_t wanted = (size_t) std::max (16, cfg.maxColumns);
    if (columns.size() != wanted)
    {
        columns.assign (wanted, std::vector<float>());
        head = count = 0;
    }
}

void Spectrogram::clear()
{
    for (auto& c : columns) c.clear();
    head = count = 0;
}

void Spectrogram::process (const float* left, const float* right, int numSamples)
{
    analyzer.process (left, right, numSamples);

    if (! analyzer.consumeNewFrame() || hold || columns.empty())
        return;

    const auto& bins = analyzer.getBinsDb();
    columns[(size_t) head] = bins;
    head = (head + 1) % (int) columns.size();
    if (count < (int) columns.size()) ++count;
}

float Spectrogram::getPixel (int col, int bin) const
{
    if (count <= 0 || columns.empty() || col < 0 || col >= count) return -200.0f; // v0.84: bounds (antes col fuera de rango envolvía)

    // col 0 = oldest visible column
    const int size = (int) columns.size();
    int idx = (head - count + col) % size;
    if (idx < 0) idx += size;

    const auto& c = columns[(size_t) idx];
    if (bin < 0 || bin >= (int) c.size()) return -200.0f;
    return c[(size_t) bin];
}

const std::vector<float>& Spectrogram::getColumn (int col) const
{
    static const std::vector<float> empty;
    if (count <= 0 || columns.empty() || col < 0 || col >= count) return empty;

    const int size = (int) columns.size();
    int idx = (head - count + col) % size;
    if (idx < 0) idx += size;
    return columns[(size_t) idx];
}
