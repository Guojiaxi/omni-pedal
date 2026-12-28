#pragma once

#include <cstddef>

namespace omni {

// Placeholders until the instrument's level is measured. Raising either needs
// the player's agreement (docs/design.md, "Loudness cap"), and nothing can set
// them at run time.
inline constexpr float kAverageCap = 0.1F;     // -20 dBFS RMS over 50 ms.
inline constexpr float kPeakCap = 0.5011872F;  // -6 dBFS.

// Holds the average level under kAverageCap once it has settled. While the
// sound keeps growing, it follows slightly late and lets a little through.
class AverageCap {
 public:
  float process(float x);

 private:
  // The 50 ms window is kept as 1 ms sums, which costs 50 floats instead of 2400.
  static constexpr std::size_t kBucketFrames = 48;
  static constexpr std::size_t kBuckets = 50;
  static constexpr std::size_t kShortBuckets = 10;

  void next_bucket();

  float buckets_[kBuckets] = {};
  float window_rest_ = 0.0F;  // Sum of the finished buckets in the 50 ms window.
  float short_rest_ = 0.0F;   // The same for the last 10 ms.
  float gain_ = 1.0F;
  std::size_t bucket_ = 0;
  std::size_t fill_ = 0;
};

// Holds the average and peak level under the caps, without look-ahead. Sound
// under both caps passes through bit for bit.
class LoudnessCap {
 public:
  void process(float* block, std::size_t frames);

 private:
  AverageCap first_;
  AverageCap second_;  // Catches what the first lets through while echoes build up.
};

}  // namespace omni
