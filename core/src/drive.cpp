#include "omni/drive.hpp"

#include <cmath>
#include <cstring>

namespace omni {
namespace {

float shape(float x) {
  if (x > OMNI_DRIVE_SHAPE_LIMIT) x = OMNI_DRIVE_SHAPE_LIMIT;
  if (x < -OMNI_DRIVE_SHAPE_LIMIT) x = -OMNI_DRIVE_SHAPE_LIMIT;
  const float square = x * x;
  return x * (OMNI_DRIVE_SHAPE_A + square) / (OMNI_DRIVE_SHAPE_A + OMNI_DRIVE_SHAPE_B * square);
}

}  // namespace

void Drive::configure(const EffectConfig& config) {
  gain_ = config.values[drive::kGain];
  tone_ = config.values[drive::kTone];
  level_db_ = config.values[drive::kLevelDb];
  input_gain_ = std::pow(10.0F, OMNI_DRIVE_FULL_GAIN_DB / OMNI_DB_PER_DECADE * gain_);
  output_gain_ = std::pow(10.0F, level_db_ / OMNI_DB_PER_DECADE);
  const float cutoff = OMNI_DRIVE_TONE_DARKEST_HZ *
                       std::pow(OMNI_DRIVE_TONE_BRIGHTEST_HZ / OMNI_DRIVE_TONE_DARKEST_HZ, tone_);
  tone_coefficient_ = 1.0F - std::exp(-static_cast<float>(OMNI_TWO_PI) * cutoff /
                                      static_cast<float>(OMNI_SAMPLE_RATE_HZ));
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
  float input[kUpHistory + OMNI_MAX_BLOCK_FRAMES];
  float shaped[kDownHistory + OMNI_DRIVE_OVERSAMPLE * OMNI_MAX_BLOCK_FRAMES];
  std::memcpy(input, up_history_, sizeof up_history_);
  std::memcpy(input + kUpHistory, block, frames * sizeof(float));
  std::memcpy(shaped, down_history_, sizeof down_history_);

  float* next = shaped + kDownHistory;
  for (std::size_t n = 0; n < frames; ++n) {
    for (std::size_t phase = 0; phase < OMNI_DRIVE_OVERSAMPLE; ++phase) {
      float sum = 0.0F;
      const float* sample = input + kUpHistory + n;
      for (std::size_t k = phase; k < OMNI_DRIVE_FIR_TAPS; k += OMNI_DRIVE_OVERSAMPLE) {
        sum += kDriveFir[k] * *sample--;
      }
      // Inserting zeros divides the level by the oversampling factor.
      *next++ = shape(input_gain_ * static_cast<float>(OMNI_DRIVE_OVERSAMPLE) * sum);
    }
  }

  for (std::size_t n = 0; n < frames; ++n) {
    const float* newest = shaped + kDownHistory + OMNI_DRIVE_OVERSAMPLE * n;
    float sum = 0.0F;
    for (std::size_t k = 0; k < OMNI_DRIVE_FIR_TAPS; ++k) sum += kDriveFir[k] * *(newest - k);
    tone_state_ += tone_coefficient_ * (sum - tone_state_);
    block[n] = output_gain_ * tone_state_;
  }

  std::memcpy(up_history_, input + frames, sizeof up_history_);
  std::memcpy(down_history_, shaped + OMNI_DRIVE_OVERSAMPLE * frames, sizeof down_history_);
}

}  // namespace omni
