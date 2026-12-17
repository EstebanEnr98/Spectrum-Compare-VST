#pragma once

#include <vector>

// Correlation meter + Lissajous point cloud.
class PhaseScope
{
public:
    struct Point { float x = 0.0f, y = 0.0f; };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    float getCorrelation() const noexcept { return corr; }
    const std::vector<Point>& getPoints() const noexcept { return points; }
    const std::vector<float>& getPointAlpha() const noexcept { return pointAlpha; }
    int getPointCount() const noexcept { return pointCount; }

    void setResolution (int r) noexcept { decim = (r == 0 ? 16 : r == 1 ? 8 : r == 2 ? 4 : 2); }
    void setPersistence (int p) noexcept { trailDecay = (p == 0 ? 0.0f : p == 1 ? 0.85f : p == 2 ? 0.93f : 0.97f); }

private:
    double sr = 48000.0;
    std::vector<double> ringL2, ringR2, ringLR;
    double sumLL = 0.0, sumRR = 0.0, sumLR = 0.0;
    int idx = 0, len = 0;

    std::vector<Point> points;
    std::vector<float>  pointAlpha;
    int head = 0, pointCount = 0;
    int decim = 4;
    float trailDecay = 0.93f;

    float corr = 0.0f;
};
