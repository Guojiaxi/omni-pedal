#pragma once

#include <cstddef>

#include "omni/audio.hpp"
#include "omni/config.hpp"
#include "omni/drive_fir.hpp"

namespace omni {

// Distortion with 4x oversampling, a tone control and an output level.
class Drive {
 public:
  static constexpr std::size_t kOversample = 4;
  // Both filters are linear phase, each (taps - 1) / 2 samples late at 4x.
  static constexpr std::size_t kLatencyFrames = (kDriveFirTaps - 1) / kOversample;

  void configure(const EffectConfig& config);
  void process(float* block, std::size_t frames);
  void reset();
  EffectConfig config() const;
  std::size_t latency() const { return kLatencyFrames; }

 private:
  static constexpr std::size_t kUpHistory = (kDriveFirTaps - 1) / kOversample;
  static constexpr std::size_t kDownHistory = kDriveFirTaps - 1;

  float gain_ = 0.0F;
  float tone_ = 0.0F;
  float level_db_ = 0.0F;
  float input_gain_ = 1.0F;
  float output_gain_ = 1.0F;
  float tone_coefficient_ = 1.0F;
  float tone_state_ = 0.0F;
  float up_history_[kUpHistory] = {};
  float down_history_[kDownHistory] = {};
};

}  // namespace omni
