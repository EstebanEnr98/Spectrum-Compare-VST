#pragma once
#include <algorithm>
#include <cmath>

// Presentation only: the processor's raw measurements are not changed.
// levelDb is the maximum observed since the previous GUI read.
struct MeterBallistics {
 float bar = -48.f, held = -48.f;
 double holdSeconds = 0;
 void reset() noexcept { bar = held = -48.f; holdSeconds = 0; }
 void advance(float levelDb, double seconds) noexcept {
  if (!std::isfinite(levelDb)) levelDb = -48.f;
  levelDb = std::clamp(levelDb, -200.f, 6.f);
  seconds = std::clamp(seconds, 0.0, 0.1);
  if (levelDb >= bar) bar = levelDb;
  else bar += float((1.0-std::exp(-seconds/0.16))*(levelDb-bar));
  if (levelDb >= held) { held = levelDb; holdSeconds = 0; }
  else { holdSeconds += seconds; if (holdSeconds > 1.0) held = std::max(bar, held-float(18.0*seconds)); }
 }
};
