#include "omni/drive.hpp"

#include <cmath>
#include <cstring>

namespace omni {
namespace {

constexpr float kTwoPi = 6.283185307F;

float shape(float x) {
  x = x > 3.0F ? 3.0F : (x < -3.0F ? -3.0F : x);
  const float square = x * x;
  return x * (27.0F + square) / (27.0F + 9.0F * square);
}

}  // namespace

void Drive::configure(const EffectConfig& config) {
  gain_ = config.values[drive::kGain];
  tone_ = config.values[drive::kTone];
  level_db_ = config.values[drive::kLevelDb];
  input_gain_ = std::pow(10.0F, 2.0F * gain_);  // 0 to 40 dB.
  output_gain_ = std::pow(10.0F, level_db_ / 20.0F);
  const float cutoff = 800.0F * std::pow(15.0F, tone_);  // 800 Hz to 12 kHz.
  tone_coefficient_ = 1.0F - std::exp(-kTwoPi * cutoff / kSampleRate);
  reset();
}

void Drive::reset() {
  tone_state_ = 0.0F;
  std::memset(up_history_, 0, sizeof up_history_);
  std::memset(down_history_, 0, sizeof down_history_);
}

EffectConfig Drive::config() const {
  EffectConfig out{EffectType::kDrive, {}};
  out.values[drive::kGain] = gain_;
  out.values[drive::kTone] = tone_;
  out.values[drive::kLevelDb] = level_db_;
  return out;
}

void Drive::process(float* block, std::size_t frames) {
  // Each filter reads a history followed by this block, so neither wraps.
  float input[kUpHistory + kMaxBlockFrames];
  float shaped[kDownHistory + kOversample * kMaxBlockFrames];
  std::memcpy(input, up_history_, sizeof up_history_);
  std::memcpy(input + kUpHistory, block, frames * sizeof(float));
  std::memcpy(shaped, down_history_, sizeof down_history_);

  float* next = shaped + kDownHistory;
  for (std::size_t n = 0; n < frames; ++n) {
    for (std::size_t phase = 0; phase < kOversample; ++phase) {
      float sum = 0.0F;
      const float* sample = input + kUpHistory + n;
      for (std::size_t k = phase; k < kDriveFirTaps; k += kOversample) sum += kDriveFir[k] * *sample--;
      // Inserting zeros divides the level by the oversampling factor.
      *next++ = shape(input_gain_ * static_cast<float>(kOversample) * sum);
    }
  }

  for (std::size_t n = 0; n < frames; ++n) {
    const float* newest = shaped + kDownHistory + kOversample * n;
    float sum = 0.0F;
    for (std::size_t k = 0; k < kDriveFirTaps; ++k) sum += kDriveFir[k] * *(newest - k);
    tone_state_ += tone_coefficient_ * (sum - tone_state_);
    block[n] = output_gain_ * tone_state_;
  }

  std::memcpy(up_history_, input + frames, sizeof up_history_);
  std::memcpy(down_history_, shaped + kOversample * frames, sizeof down_history_);
}

}  // namespace omni
