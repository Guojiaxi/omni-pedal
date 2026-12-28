#include "omni/eq.hpp"

#include <cmath>

#include "omni/defines.h"

namespace omni {
namespace {

// Coefficients after Robert Bristow-Johnson's Audio EQ Cookbook. Computed in
// double, because 1 - cos(w0) loses most of a float's precision at 40 Hz.
struct Design {
  double a, cosine, sine;

  Design(float hz, float db)
      // The cookbook's A is the square root of the band's gain.
      : a(std::pow(10.0,
                   static_cast<double>(db) / (2.0 * static_cast<double>(OMNI_DB_PER_DECADE)))),
        cosine(std::cos(angle(hz))),
        sine(std::sin(angle(hz))) {}

  static double angle(float hz) {
    return OMNI_TWO_PI * static_cast<double>(hz) / static_cast<double>(OMNI_SAMPLE_RATE_HZ);
  }
};

struct Coefficients {
  double b0, b1, b2, a0, a1, a2;
};

Coefficients peak(float hz, float db) {
  const Design d(hz, db);
  const double alpha = d.sine / (2.0 * OMNI_EQ_MID_Q);
  return {1.0 + alpha * d.a, -2.0 * d.cosine, 1.0 - alpha * d.a,
          1.0 + alpha / d.a, -2.0 * d.cosine, 1.0 - alpha / d.a};
}

// Shelf slope 1. `side` is +1 for a low shelf and -1 for a high shelf.
Coefficients shelf(float hz, float db, double side) {
  const Design d(hz, db);
  const double plus = d.a + 1.0;
  const double minus = (d.a - 1.0) * side;
  const double slope = std::sqrt(2.0 * d.a) * d.sine;  // 2 sqrt(A) alpha
  return {d.a * (plus - minus * d.cosine + slope), 2.0 * d.a * (minus - plus * d.cosine),
          d.a * (plus - minus * d.cosine - slope), plus + minus * d.cosine + slope,
          -2.0 * (minus + plus * d.cosine),        plus + minus * d.cosine - slope};
}

}  // namespace

void Eq::configure(const EffectConfig& config) {
  for (std::size_t i = 0; i < eq::kCount; ++i) values_[i] = config.values[i];
  const Coefficients designs[OMNI_EQ_BANDS] = {
      shelf(values_[eq::kLowHz], values_[eq::kLowDb], 1.0),
      peak(values_[eq::kMidHz], values_[eq::kMidDb]),
      shelf(values_[eq::kHighHz], values_[eq::kHighDb], -1.0),
  };
  for (std::size_t i = 0; i < OMNI_EQ_BANDS; ++i) {
    const Coefficients& c = designs[i];
    bands_[i] = {static_cast<float>(c.b0 / c.a0),
                 static_cast<float>(c.b1 / c.a0),
                 static_cast<float>(c.b2 / c.a0),
                 static_cast<float>(c.a1 / c.a0),
                 static_cast<float>(c.a2 / c.a0),
                 0.0F,
                 0.0F};
  }
}

void Eq::process(float* block, std::size_t frames) {
  for (Biquad& band : bands_) {
    for (std::size_t n = 0; n < frames; ++n) {
      const float x = block[n];
      const float y = band.b0 * x + band.z1;
      band.z1 = band.b1 * x - band.a1 * y + band.z2;
      band.z2 = band.b2 * x - band.a2 * y;
      block[n] = y;
    }
  }
}

void Eq::reset() {
  for (Biquad& band : bands_) band.z1 = band.z2 = 0.0F;
}

EffectConfig Eq::config() const {
  EffectConfig out{EffectType::kEq, {}};
  for (std::size_t i = 0; i < eq::kCount; ++i) out.values[i] = values_[i];
  return out;
}

}  // namespace omni
