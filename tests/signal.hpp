#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

#include "omni/audio.hpp"
#include "omni/config.hpp"

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kRate = 48000.0;

inline std::vector<float> sine(double hz, double amplitude, std::size_t frames) {
  std::vector<float> out(frames);
  for (std::size_t n = 0; n < frames; ++n) {
    out[n] =
        static_cast<float>(amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(n) / kRate));
  }
  return out;
}

// Amplitude of one frequency over [from, from + count), which should hold a
// whole number of its periods.
inline double amplitude_at(const std::vector<float>& x, double hz, std::size_t from,
                           std::size_t count) {
  double re = 0.0;
  double im = 0.0;
  for (std::size_t n = 0; n < count; ++n) {
    const double angle = 2.0 * kPi * hz * static_cast<double>(n) / kRate;
    re += static_cast<double>(x[from + n]) * std::cos(angle);
    im += static_cast<double>(x[from + n]) * std::sin(angle);
  }
  return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(count);
}

inline double db(double ratio) { return 20.0 * std::log10(ratio < 1e-12 ? 1e-12 : ratio); }

// Runs anything with process(float*, size_t) in pedal-sized blocks.
template <typename Effect>
std::vector<float> run(Effect& effect, std::vector<float> x) {
  for (std::size_t at = 0; at < x.size(); at += OMNI_MAX_BLOCK_FRAMES) {
    const std::size_t left = x.size() - at;
    effect.process(x.data() + at, left < OMNI_MAX_BLOCK_FRAMES ? left : OMNI_MAX_BLOCK_FRAMES);
  }
  return x;
}
