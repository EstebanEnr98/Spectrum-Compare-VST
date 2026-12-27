#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

// Pearson correlation from running sums (mean removed):
//   r = sum((L-Lm)(R-Rm)) / sqrt(sum((L-Lm)^2) * sum((R-Rm)^2))
// Returns 0 when fewer than 2 samples or when one channel has no variance.
inline float pearsonFromSums (double n, double sL, double sR,
                              double sLL, double sRR, double sLR) noexcept
{
    if (n < 2.0) return 0.0f;
    const double cov = sLR - sL * sR / n;
    const double vL  = std::max (0.0, sLL - sL * sL / n);
    const double vR  = std::max (0.0, sRR - sR * sR / n);
    const double d   = std::sqrt (vL * vR);
    if (d < 1e-12) return 0.0f;
    return (float) std::max (-1.0, std::min (1.0, cov / d));
}

// Correlation meter + Lissajous point cloud.
class PhaseScope
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    // Correlacion de Pearson en la ventana de 300 ms. La nube de puntos la
    // dibuja el panel con las muestras completas (ver PluginProcessor).
    float getCorrelation() const noexcept { return corr; }

private:
    double sr = 48000.0;
    std::vector<double> ringL, ringR, ringL2, ringR2, ringLR;
    double sumL = 0.0, sumR = 0.0, sumLL = 0.0, sumRR = 0.0, sumLR = 0.0;
    int idx = 0, len = 0, filled = 0;

    float corr = 0.0f;
};
