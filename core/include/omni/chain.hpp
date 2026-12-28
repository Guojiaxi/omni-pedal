#pragma once

#include <cstddef>
#include <variant>

#include "omni/audio.hpp"
#include "omni/config.hpp"
#include "omni/delay.hpp"
#include "omni/drive.hpp"
#include "omni/eq.hpp"

namespace omni {

// One Config's Effects in order, with their own Strength blend. An empty chain
// passes sound through unchanged.
class Chain {
 public:
  // The delay memory that `config` needs.
  static std::size_t delay_frames(const Config& config);

  // Builds the chain. `memory` must hold at least delay_frames(config).
  void configure(const Config& config, DelayMemory memory);

  // `strength` holds one value from 0 (clean) to 1 (wet) per frame. `in` and
  // `out` may be the same buffer. `frames` is at most OMNI_MAX_BLOCK_FRAMES.
  void process(const float* in, float* out, const float* strength, std::size_t frames);
  void reset();

  [[nodiscard]] std::size_t latency() const { return latency_; }
  [[nodiscard]] std::size_t effect_count() const { return count_; }
  [[nodiscard]] EffectConfig effect(std::size_t index) const;

 private:
  using Stage = std::variant<Drive, Eq, Delay>;
  static constexpr std::size_t kMaxLatency = OMNI_CONFIG_MAX_EFFECTS * Drive::kLatencyFrames;

  Stage stages_[OMNI_CONFIG_MAX_EFFECTS];
  std::size_t count_ = 0;
  std::size_t latency_ = 0;
  std::size_t clean_position_ = 0;
  float clean_[kMaxLatency] = {};  // The first latency_ entries delay the clean sound.
};

}  // namespace omni
