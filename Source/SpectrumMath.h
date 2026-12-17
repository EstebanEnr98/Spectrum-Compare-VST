#pragma once
#include <algorithm>
#include <cmath>

// JUCE frequency-only FFT magnitudes, Hann window normalized to unit mean.
// Output is estimated sinusoidal PEAK amplitude squared in one frequency band.
// Hann equivalent noise bandwidth is 1.5 bins; positive-frequency bins only.
namespace spectrum_math {

// Band power integration using rectangular window with Hann ENBW correction (1.5).
// Works for all band types (1/6 octave, 1/3 octave, etc.).
inline double bandPeakPower(const float* fft, int fftSize, double sampleRate, double lowHz, double highHz, double* magnitudeSumPower = nullptr) noexcept {
  if (magnitudeSumPower) *magnitudeSumPower = 0.0;
  if (!fft || fftSize < 4 || !std::isfinite(sampleRate) || sampleRate <= 0.0 ||
      !std::isfinite(lowHz) || !std::isfinite(highHz) || lowHz < 0.0 || highHz <= lowHz)
    return 0.0;
  const double spacing = sampleRate / fftSize;
  const int maxBin = fftSize / 2 - 1;
  const double maxFreq = maxBin * spacing;
  if (lowHz >= sampleRate * 0.5) return 0.0;
  const double lower = std::max(spacing, lowHz);
  const double upper = std::min(maxFreq, highHz);
  if (lower > upper) return 0.0;
  const int first = std::max(1, static_cast<int>(std::ceil(lower / spacing)));
  const int last = std::min(maxBin, static_cast<int>(std::floor(upper / spacing)));
  double power = 0.0;
  for (int k = first; k <= last; ++k) {
   const double v = fft[k] / (fftSize * 0.5);
   power += v * v;
  }
  const double result = power / 1.5;
  if (magnitudeSumPower) *magnitudeSumPower = result;
  return result;
}

inline double peakToRmsPower(double p) noexcept {return p*0.5;}

} // namespace spectrum_math