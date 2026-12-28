#include "omni/chain.hpp"

#include <cstring>

namespace omni {
namespace {

// std::visit would pull in exception support.
template <typename Stage, typename Action>
void with(Stage& stage, Action action) {
  if (auto* d = std::get_if<Drive>(&stage)) {
    action(*d);
  } else if (auto* e = std::get_if<Eq>(&stage)) {
    action(*e);
  } else if (auto* l = std::get_if<Delay>(&stage)) {
    action(*l);
  }
}

}  // namespace

std::size_t Chain::delay_frames(const Config& config) {
  std::size_t total = 0;
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    if (config.effects[i].type == EffectType::kDelay) total += Delay::frames_for(config.effects[i]);
  }
  return total;
}

void Chain::configure(const Config& config, DelayMemory memory) {
  count_ = config.effect_count;
  latency_ = 0;
  for (std::size_t i = 0; i < count_; ++i) {
    const EffectConfig& effect = config.effects[i];
    switch (effect.type) {
      case EffectType::kDrive:
        stages_[i].emplace<Drive>().configure(effect);
        latency_ += Drive::kLatencyFrames;
        break;
      case EffectType::kEq:
        stages_[i].emplace<Eq>().configure(effect);
        break;
      case EffectType::kDelay: {
        const std::size_t frames = Delay::frames_for(effect);
        stages_[i].emplace<Delay>().configure(effect, {memory.data, frames});
        memory = {memory.data + frames, memory.frames - frames};
        break;
      }
    }
  }
  clean_position_ = 0;
  std::memset(clean_, 0, sizeof clean_);
}

void Chain::process(const float* in, float* out, const float* strength, std::size_t frames) {
  if (count_ == 0) {
    if (out != in) std::memcpy(out, in, frames * sizeof(float));
    return;
  }
  float wet[OMNI_MAX_BLOCK_FRAMES];
  std::memcpy(wet, in, frames * sizeof(float));
  for (std::size_t i = 0; i < count_; ++i) {
    with(stages_[i], [&](auto& effect) { effect.process(wet, frames); });
  }
  for (std::size_t n = 0; n < frames; ++n) {
    float clean = in[n];
    if (latency_ != 0) {
      const float delayed = clean_[clean_position_];
      clean_[clean_position_] = clean;
      clean = delayed;
      if (++clean_position_ == latency_) clean_position_ = 0;
    }
    // This form is exact at both ends.
    out[n] = (1.0F - strength[n]) * clean + strength[n] * wet[n];
  }
}

void Chain::reset() {
  for (std::size_t i = 0; i < count_; ++i) {
    with(stages_[i], [](auto& effect) { effect.reset(); });
  }
  clean_position_ = 0;
  std::memset(clean_, 0, sizeof clean_);
}

EffectConfig Chain::effect(std::size_t index) const {
  EffectConfig out{};
  with(stages_[index], [&](const auto& effect) { out = effect.config(); });
  return out;
}

}  // namespace omni
