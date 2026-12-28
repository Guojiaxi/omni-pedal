#include "omni/loudness_cap.hpp"

#include <cmath>

namespace omni {
namespace {

constexpr float kAttack = 0.0206F;     // 1 ms time constant at 48 kHz.
constexpr float kRelease = 0.0000694F;  // 300 ms.
// Aim 0.1 dB under the average cap, so that ripple in the estimate stays under it.
constexpr float kAim = 0.99F * kAverageCap;
// Stacked boosts can push the chain hundreds of dB over full scale. Clipping
// there first, at +60 dBFS, keeps the gain within reach and the sums finite.
constexpr float kInputLimit = 1000.0F;

}  // namespace

float AverageCap::process(float x) {
  constexpr float kWindowFrames = static_cast<float>(kBuckets * kBucketFrames);
  constexpr float kShortFrames = static_cast<float>(kShortBuckets * kBucketFrames);
  buckets_[bucket_] += x * x;

  // The 10 ms mean follows a sudden rise sooner than the 50 ms mean, so the
  // gain is taken from whichever is louder. Only the 50 ms mean, which is what
  // the cap is defined on, decides whether to act at all.
  const float window = (window_rest_ + buckets_[bucket_]) / kWindowFrames;
  float target = 1.0F;
  if (window > kAverageCap * kAverageCap) {
    const float recent = (short_rest_ + buckets_[bucket_]) / kShortFrames;
    target = kAim / std::sqrt(recent > window ? recent : window);
  }
  gain_ += (target < gain_ ? kAttack : kRelease) * (target - gain_);
  // The release never quite arrives by itself.
  if (target >= 1.0F && gain_ > 0.999F) gain_ = 1.0F;

  if (++fill_ == kBucketFrames) next_bucket();
  return gain_ * x;
}

// Adds the sums afresh each time, so no rounding error can build up.
void AverageCap::next_bucket() {
  fill_ = 0;
  bucket_ = (bucket_ + 1) % kBuckets;
  buckets_[bucket_] = 0.0F;
  window_rest_ = 0.0F;
  short_rest_ = 0.0F;
  for (std::size_t age = 1; age < kBuckets; ++age) {
    const float sum = buckets_[(bucket_ + kBuckets - age) % kBuckets];
    window_rest_ += sum;
    if (age < kShortBuckets) short_rest_ += sum;
  }
}

void LoudnessCap::process(float* block, std::size_t frames) {
  for (std::size_t n = 0; n < frames; ++n) {
    float x = block[n];
    if (!std::isfinite(x)) x = 0.0F;
    if (x > kInputLimit) x = kInputLimit;
    if (x < -kInputLimit) x = -kInputLimit;
    float y = second_.process(first_.process(x));
    if (y > kPeakCap) y = kPeakCap;
    if (y < -kPeakCap) y = -kPeakCap;
    block[n] = y;
  }
}

}  // namespace omni
