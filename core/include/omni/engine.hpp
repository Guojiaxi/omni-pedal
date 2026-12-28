#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "omni/chain.hpp"
#include "omni/config.hpp"
#include "omni/loudness_cap.hpp"

namespace omni {

// Worst-case share of the processor, from 0 to 1. Each Platform supplies its own.
struct PlatformCosts {
  float effect[kEffectTypeCount];
  float overhead;
  float limit_per_chain;
};

// Travels over Links, as a rejection: see docs/messages.md. Never renumber it.
enum class LoadResult : std::uint8_t {
  kAccepted = 0,
  kTooMuchProcessor = 1,
  kTooMuchMemory = 2,
  kMismatch = 3,
  kBusy = 4,
};

// A short sentence for the screen or a Link reply.
std::string_view describe(LoadResult result);

// Runs the active Config and changes to a new one without interrupting the sound.
//
// Two callers share an Engine: the main loop calls load(), and the audio
// interrupt calls process(). The standby chain belongs to the main loop while
// `phase_` is kIdle and to the audio interrupt otherwise, so neither ever waits.
class Engine {
 public:
  // The Platform owns the delay memory. Each chain uses one half of it, and only
  // as much as its Config needs.
  Engine(DelayMemory memory, const PlatformCosts& costs);

  ~Engine() = default;
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Main loop. Runs the Fit and Prepare steps, then hands the new chain to
  // process(). Anything but kAccepted leaves the sound unchanged.
  LoadResult load(const Config& config);

  // Main loop. True until the crossfade started by load() has finished.
  [[nodiscard]] bool changing() const {
    return phase_.load(std::memory_order_acquire) != Phase::kIdle;
  }

  // Any caller. From 0 (clean) to 1 (the whole Config).
  void set_strength(float strength) { strength_.store(strength, std::memory_order_relaxed); }

  // Audio interrupt. `in` and `out` may be the same buffer. `frames` is at most
  // OMNI_MAX_BLOCK_FRAMES.
  void process(const float* in, float* out, std::size_t frames);

 private:
  enum class Phase : std::uint8_t { kIdle, kReady, kFading };

  PlatformCosts costs_;
  // Set from the constructor's argument, which the check overlooks.
  // NOLINTNEXTLINE(cppcoreguidelines-use-default-member-init,modernize-use-default-member-init)
  DelayMemory memory_[2];
  Chain chains_[2];
  LoudnessCap cap_;
  std::atomic<Phase> phase_{Phase::kIdle};
  std::atomic<float> strength_{1.0F};
  float smoothed_strength_ = 1.0F;
  std::uint16_t fade_position_ = 0;
  std::uint8_t active_ = 0;
};

}  // namespace omni
