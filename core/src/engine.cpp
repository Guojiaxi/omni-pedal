#include "omni/engine.hpp"

#include <algorithm>
#include <cstring>

namespace omni {
namespace {

static_assert(sizeof(Engine) <= OMNI_ENGINE_SIZE_CEILING,
              "Engine must stay small; delay lines live elsewhere");
static_assert(std::atomic<float>::is_always_lock_free, "the audio interrupt must never wait");

// Strength moves at most this much per sample.
constexpr float kStrengthStep = 1.0F / static_cast<float>(OMNI_STRENGTH_RAMP_FRAMES);

bool reads_back(const Chain& chain, const Config& config) {
  if (chain.effect_count() != config.effect_count) return false;
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    const EffectConfig built = chain.effect(i);
    const EffectConfig& wanted = config.effects[i];
    if (built.type != wanted.type) return false;
    for (std::size_t p = 0; p < spec(wanted.type).param_count; ++p) {
      if (built.values[p] != wanted.values[p]) return false;
    }
  }
  return true;
}

}  // namespace

std::string_view describe(LoadResult result) {
  switch (result) {
    case LoadResult::kAccepted: return "the Config was accepted";
    case LoadResult::kTooMuchProcessor: return "needs more processor than is allowed";
    case LoadResult::kTooMuchMemory: return "needs more delay memory than there is";
    case LoadResult::kMismatch: return "the built chain does not match the Config";
    case LoadResult::kBusy: return "still changing";
  }
  return "unknown error";
}

Engine::Engine(DelayMemory memory, const PlatformCosts& costs)
    : costs_(costs),
      memory_{{memory.data, memory.frames / 2},
              {memory.data + memory.frames / 2, memory.frames / 2}} {}

LoadResult Engine::load(const Config& config) {
  if (changing()) return LoadResult::kBusy;
  const std::size_t standby = active_ ^ 1U;

  float processor = costs_.overhead;
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    processor += costs_.effect[static_cast<std::size_t>(config.effects[i].type)];
  }
  if (processor > costs_.limit_per_chain) return LoadResult::kTooMuchProcessor;
  if (Chain::delay_frames(config) > memory_[standby].frames) return LoadResult::kTooMuchMemory;

  chains_[standby].configure(config, memory_[standby]);
  if (!reads_back(chains_[standby], config)) return LoadResult::kMismatch;

  phase_.store(Phase::kReady, std::memory_order_release);
  return LoadResult::kAccepted;
}

void Engine::process(const float* in, float* out, std::size_t frames) {
  if (frames > OMNI_MAX_BLOCK_FRAMES) frames = OMNI_MAX_BLOCK_FRAMES;
  float dry[OMNI_MAX_BLOCK_FRAMES];
  std::memcpy(dry, in, frames * sizeof(float));

  float target = strength_.load(std::memory_order_relaxed);
  if (!(target > 0.0F)) target = 0.0F;
  target = std::min(target, 1.0F);
  float strength[OMNI_MAX_BLOCK_FRAMES];
  for (std::size_t n = 0; n < frames; ++n) {
    const float left = target - smoothed_strength_;
    if (left > kStrengthStep) {
      smoothed_strength_ += kStrengthStep;
    } else if (left < -kStrengthStep) {
      smoothed_strength_ -= kStrengthStep;
    } else {
      smoothed_strength_ = target;
    }
    strength[n] = smoothed_strength_;
  }

  Phase phase = phase_.load(std::memory_order_acquire);
  if (phase == Phase::kReady) {
    fade_position_ = 0;
    phase = Phase::kFading;
    phase_.store(phase, std::memory_order_release);
  }

  chains_[active_].process(dry, out, strength, frames);
  if (phase == Phase::kFading) {
    float next[OMNI_MAX_BLOCK_FRAMES];
    chains_[active_ ^ 1U].process(dry, next, strength, frames);
    for (std::size_t n = 0; n < frames; ++n) {
      if (fade_position_ < OMNI_CROSSFADE_FRAMES) ++fade_position_;
      const float weight =
          static_cast<float>(fade_position_) / static_cast<float>(OMNI_CROSSFADE_FRAMES);
      out[n] = (1.0F - weight) * out[n] + weight * next[n];
    }
    if (fade_position_ == OMNI_CROSSFADE_FRAMES) {
      active_ ^= 1U;
      // Hands the old chain back to the main loop, so it comes last.
      phase_.store(Phase::kIdle, std::memory_order_release);
    }
  }

  cap_.process(out, frames);
}

}  // namespace omni
