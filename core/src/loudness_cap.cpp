#include "omni/loudness_cap.hpp"

#include <cmath>

namespace omni {
float AverageCap::process(float x) {
  constexpr auto kWindowFrames = static_cast<float>(OMNI_CAP_BUCKETS * OMNI_CAP_BUCKET_FRAMES);
  constexpr auto kShortFrames = static_cast<float>(OMNI_CAP_SHORT_BUCKETS * OMNI_CAP_BUCKET_FRAMES);
  buckets_[bucket_] += x * x;

  // The short mean follows a sudden rise sooner than the long one, so the
  // gain is taken from whichever is louder. Only the long mean, which is what
  // the cap is defined on, decides whether to act at all.
  const float window = (window_rest_ + buckets_[bucket_]) / kWindowFrames;
  float target = 1.0F;
  if (window > OMNI_CAP_AVERAGE * OMNI_CAP_AVERAGE) {
    const float recent = (short_rest_ + buckets_[bucket_]) / kShortFrames;
    target = OMNI_CAP_AIM / std::sqrt(recent > window ? recent : window);
  }
  gain_ += (target < gain_ ? OMNI_CAP_ATTACK : OMNI_CAP_RELEASE) * (target - gain_);
  // The release never quite arrives by itself.
  if (target >= 1.0F && gain_ > OMNI_CAP_RELEASED) gain_ = 1.0F;

  if (++fill_ == OMNI_CAP_BUCKET_FRAMES) next_bucket();
  return gain_ * x;
}

// Adds the sums afresh each time, so no rounding error can build up.
void AverageCap::next_bucket() {
  fill_ = 0;
  bucket_ = (bucket_ + 1) % OMNI_CAP_BUCKETS;
  buckets_[bucket_] = 0.0F;
  window_rest_ = 0.0F;
  short_rest_ = 0.0F;
  for (std::size_t age = 1; age < OMNI_CAP_BUCKETS; ++age) {
    const float sum = buckets_[(bucket_ + OMNI_CAP_BUCKETS - age) % OMNI_CAP_BUCKETS];
    window_rest_ += sum;
    if (age < OMNI_CAP_SHORT_BUCKETS) short_rest_ += sum;
  }
}

void LoudnessCap::process(float* block, std::size_t frames) {
  for (std::size_t n = 0; n < frames; ++n) {
    float x = block[n];
    if (!std::isfinite(x)) x = 0.0F;
    if (x > OMNI_CAP_INPUT_LIMIT) x = OMNI_CAP_INPUT_LIMIT;
    if (x < -OMNI_CAP_INPUT_LIMIT) x = -OMNI_CAP_INPUT_LIMIT;
    float y = second_.process(first_.process(x));
    if (y > OMNI_CAP_PEAK) y = OMNI_CAP_PEAK;
    if (y < -OMNI_CAP_PEAK) y = -OMNI_CAP_PEAK;
    block[n] = y;
  }
}

}  // namespace omni
