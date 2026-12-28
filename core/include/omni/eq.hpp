#pragma once

#include <cstddef>

#include "omni/config.hpp"

namespace omni {

// Low shelf, middle peak and high shelf.
class Eq {
 public:
  void configure(const EffectConfig& config);
  void process(float* block, std::size_t frames);
  void reset();
  EffectConfig config() const;
  std::size_t latency() const { return 0; }

 private:
  // Transposed direct form II, with a0 divided out.
  struct Biquad {
    float b0, b1, b2, a1, a2;
    float z1, z2;
  };

  float values_[eq::kCount] = {};
  Biquad bands_[OMNI_EQ_BANDS] = {};
};

}  // namespace omni
