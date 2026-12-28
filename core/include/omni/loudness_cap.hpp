#pragma once

#include <cstddef>

#include "omni/defines.h"

namespace omni {

// Holds the average level under OMNI_CAP_AVERAGE once it has settled. While the
// sound keeps growing, it follows slightly late and lets a little through.
class AverageCap {
 public:
  float process(float x);

 private:
  void next_bucket();

  float buckets_[OMNI_CAP_BUCKETS] = {};
  float window_rest_ = 0.0F;  // Sum of the finished buckets in the window.
  float short_rest_ = 0.0F;   // The same for the short window.
  float gain_ = 1.0F;
  std::size_t bucket_ = 0;
  std::size_t fill_ = 0;
};

// Holds the average and peak level under the caps, without look-ahead. Sound
// under both caps passes through bit for bit. Nothing can set the caps at run time.
class LoudnessCap {
 public:
  void process(float* block, std::size_t frames);

 private:
  AverageCap first_;
  AverageCap second_;  // Catches what the first lets through while echoes build up.
};

}  // namespace omni
