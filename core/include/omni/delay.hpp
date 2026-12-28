#pragma once

#include <cstddef>

#include "omni/audio.hpp"
#include "omni/config.hpp"

namespace omni {

// Echoes. The line lives in memory that the caller owns.
class Delay {
 public:
  // The line length that `config` needs.
  static std::size_t frames_for(const EffectConfig& config);

  // `memory` must hold at least frames_for(config). It is not cleared.
  void configure(const EffectConfig& config, DelayMemory memory);
  void process(float* block, std::size_t frames);
  // Forgets all echoes without touching the memory.
  void reset();
  EffectConfig config() const;
  std::size_t latency() const { return 0; }

 private:
  float time_ms_ = 0.0F;
  float feedback_ = 0.0F;
  float mix_ = 0.0F;
  float* line_ = nullptr;
  std::size_t length_ = 0;
  std::size_t position_ = 0;
  std::size_t filled_ = 0;  // Samples written since the last reset, up to length_.
};

}  // namespace omni
