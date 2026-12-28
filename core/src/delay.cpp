#include "omni/delay.hpp"

#include <cmath>

namespace omni {

std::size_t Delay::frames_for(const EffectConfig& config) {
  constexpr auto kFramesPerMs = static_cast<float>(OMNI_FRAMES_PER_MS);
  return static_cast<std::size_t>(std::lround(config.values[delay::kTimeMs] * kFramesPerMs));
}

void Delay::configure(const EffectConfig& config, DelayMemory memory) {
  time_ms_ = config.values[delay::kTimeMs];
  feedback_ = config.values[delay::kFeedback];
  mix_ = config.values[delay::kMix];
  line_ = memory.data;
  length_ = frames_for(config);
  reset();
}

void Delay::process(float* block, std::size_t frames) {
  for (std::size_t n = 0; n < frames; ++n) {
    const float in = block[n];
    const float delayed = filled_ == length_ ? line_[position_] : 0.0F;
    line_[position_] = in + feedback_ * delayed;
    block[n] = (1.0F - mix_) * in + mix_ * delayed;
    if (++position_ == length_) position_ = 0;
    if (filled_ < length_) ++filled_;
  }
}

void Delay::reset() {
  position_ = 0;
  filled_ = 0;
}

EffectConfig Delay::config() const {
  EffectConfig out{EffectType::kDelay, {}};
  out.values[delay::kTimeMs] = time_ms_;
  out.values[delay::kFeedback] = feedback_;
  out.values[delay::kMix] = mix_;
  return out;
}

}  // namespace omni
