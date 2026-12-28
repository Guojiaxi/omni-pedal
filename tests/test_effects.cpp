#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.hpp"
#include "omni/chain.hpp"
#include "signal.hpp"

using omni::EffectConfig;
using omni::EffectType;

namespace {

EffectConfig drive_config(float gain, float tone, float level_db) {
  return {EffectType::kDrive, {gain, tone, level_db}};
}

std::vector<float> through_drive(const EffectConfig& config, std::vector<float> x) {
  omni::Drive drive;
  drive.configure(config);
  return run(drive, std::move(x));
}

double drive_gain_db(const EffectConfig& config, double hz) {
  const double in = 1e-5;  // Far below the knee, even with 40 dB ahead of it.
  const auto out = through_drive(config, sine(hz, in, 9600));
  return db(amplitude_at(out, hz, 4800, 4800) / in);
}

double eq_gain_db(const EffectConfig& config, double hz) {
  omni::Eq eq;
  eq.configure(config);
  const auto out = run(eq, sine(hz, 0.01, 96000));
  return db(amplitude_at(out, hz, 48000, 48000) / 0.01);
}

}  // namespace

TEST(drive_is_twelve_frames_late) {
  CHECK(omni::Drive::kLatencyFrames == 12);
  std::vector<float> impulse(480, 0.0F);
  impulse[100] = 1e-4F;
  const auto out = through_drive(drive_config(0.0F, 1.0F, 0.0F), impulse);
  const auto peak = std::max_element(out.begin(), out.end(),
                                     [](float a, float b) { return std::fabs(a) < std::fabs(b); });
  CHECK(peak - out.begin() == 112);
}

TEST(drive_gain_is_even_db_steps_to_40) {
  for (const float gain : {0.0F, 0.25F, 0.5F, 1.0F}) {
    CHECK(std::fabs(drive_gain_db(drive_config(gain, 1.0F, 0.0F), 200.0) -
                    40.0 * static_cast<double>(gain)) < 0.1);
  }
}

TEST(drive_level_scales_the_output) {
  for (const float level : {-24.0F, -6.0F, 12.0F}) {
    CHECK(std::fabs(drive_gain_db(drive_config(0.0F, 1.0F, level), 200.0) -
                    static_cast<double>(level)) < 0.1);
  }
  const auto loud = through_drive(drive_config(1.0F, 0.5F, 0.0F), sine(200.0, 0.5, 4800));
  const auto soft = through_drive(drive_config(1.0F, 0.5F, -12.0F), sine(200.0, 0.5, 4800));
  const auto ratio = static_cast<float>(std::pow(10.0, -12.0 / 20.0));
  for (std::size_t n = 0; n < loud.size(); ++n) CHECK(std::fabs(soft[n] - ratio * loud[n]) < 1e-5F);
}

TEST(drive_tone_runs_from_800_hz_to_12_khz) {
  // A one-pole low-pass is 3 dB down at its cutoff.
  CHECK(std::fabs(drive_gain_db(drive_config(0.0F, 0.0F, 0.0F), 800.0) + 3.0) < 0.3);
  CHECK(drive_gain_db(drive_config(0.0F, 1.0F, 0.0F), 800.0) > -0.3);
  CHECK(drive_gain_db(drive_config(0.0F, 0.0F, 0.0F), 8000.0) < -17.0);
}

TEST(drive_saturates_at_one_before_the_filters) {
  // A constant far past the knee settles at the shaper's ceiling.
  const auto out = through_drive(drive_config(1.0F, 1.0F, 0.0F), std::vector<float>(960, 0.5F));
  CHECK(std::fabs(out.back() - 1.0F) < 0.01F);
}

// Reports the worst alias, and the same curve run at 48 kHz for comparison.
TEST(drive_aliasing_report) {
  const auto in = sine(5000.0, 0.5, 9600);
  const auto out = through_drive(drive_config(1.0F, 1.0F, 0.0F), in);
  std::vector<float> naive = in;
  float low_pass = 0.0F;
  for (float& x : naive) {
    const float v = std::min(3.0F, std::max(-3.0F, 100.0F * x));
    low_pass += 0.792F * (v * (27.0F + v * v) / (27.0F + 9.0F * v * v) - low_pass);
    x = low_pass;
  }
  // Everything here repeats at 1 kHz. Real harmonics are the multiples of 5 kHz.
  const auto worst_alias = [](const std::vector<float>& y, int top_khz, int& at_khz) {
    double worst = 0.0;
    for (int khz = 1; khz <= top_khz; ++khz) {
      if (khz % 5 == 0) continue;
      const double a = amplitude_at(y, 1000.0 * khz, 4800, 4800);
      if (a > worst) {
        worst = a;
        at_khz = khz;
      }
    }
    return db(worst / amplitude_at(y, 5000.0, 4800, 4800));
  };
  for (const int top : {23, 16}) {
    int here = 0;
    int there = 0;
    const double with = worst_alias(out, top, here);
    const double without = worst_alias(naive, top, there);
    std::printf(
        "drive aliasing, 5 kHz at full gain, up to %d kHz: worst %.1f dB at %d kHz "
        "(%.1f dB at %d kHz without oversampling)\n",
        top, with, here, without, there);
    CHECK(with < without);
  }
}

TEST(eq_bands_give_their_configured_db) {
  const EffectConfig config{EffectType::kEq, {24.0F, 200.0F, -6.0F, 1000.0F, 4.0F, 6000.0F, 5.0F}};
  CHECK(std::fabs(eq_gain_db(config, 20.0) + 6.0) < 0.5);
  CHECK(std::fabs(eq_gain_db(config, 1000.0) - 4.0) < 0.5);
  CHECK(std::fabs(eq_gain_db(config, 20000.0) - 5.0) < 0.5);
  const EffectConfig extreme{EffectType::kEq,
                             {24.0F, 500.0F, 24.0F, 2000.0F, -24.0F, 10000.0F, -24.0F}};
  CHECK(std::fabs(eq_gain_db(extreme, 20.0) - 24.0) < 0.5);
  CHECK(std::fabs(eq_gain_db(extreme, 2000.0) + 24.0) < 0.5);
  CHECK(std::fabs(eq_gain_db(extreme, 22000.0) + 24.0) < 0.5);
}

TEST(delay_echoes_fall_by_feedback) {
  std::vector<float> memory(48000, 123.0F);  // Stale contents must never be heard.
  const EffectConfig config{EffectType::kDelay, {25.0F, 0.5F, 0.4F}};
  omni::Delay delay;
  delay.configure(config, {memory.data(), memory.size()});
  CHECK(omni::Delay::frames_for(config) == 1200);

  std::vector<float> impulse(6000, 0.0F);
  impulse[0] = 1.0F;
  const auto out = run(delay, impulse);
  for (std::size_t n = 0; n < out.size(); ++n) {
    float expected = 0.0F;
    if (n == 0) expected = 0.6F;
    if (n > 0 && n % 1200 == 0) {
      const std::size_t echo = n / 1200;
      expected = 0.4F * std::pow(0.5F, static_cast<float>(echo - 1));
    }
    CHECK(std::fabs(out[n] - expected) < 1e-6F);
  }
  CHECK(memory[1200] == 123.0F);  // Only the line it needs.
}

TEST(delay_reset_leaves_no_old_echo) {
  std::vector<float> memory(4800);
  omni::Delay delay;
  delay.configure({EffectType::kDelay, {100.0F, 0.95F, 1.0F}}, {memory.data(), memory.size()});
  run(delay, std::vector<float>(10000, 0.5F));
  delay.reset();
  for (const float y : run(delay, std::vector<float>(20000, 0.0F))) CHECK(y == 0.0F);
}

TEST(chain_reports_latency_and_reads_back) {
  omni::Config config{};
  config.effect_count = 3;
  config.effects[0] = drive_config(0.5F, 0.5F, -3.0F);
  config.effects[1] = {EffectType::kDelay, {20.0F, 0.0F, 0.0F}};
  config.effects[2] = drive_config(0.0F, 1.0F, 0.0F);
  std::vector<float> memory(omni::Chain::delay_frames(config));
  CHECK(memory.size() == 960);
  omni::Chain chain;
  chain.configure(config, {memory.data(), memory.size()});
  CHECK(chain.latency() == 24);
  CHECK(chain.effect_count() == 3);
  CHECK(chain.effect(0).type == EffectType::kDrive);
  CHECK(chain.effect(0).values[omni::drive::kLevelDb] == -3.0F);
  CHECK(chain.effect(1).type == EffectType::kDelay);
  CHECK(chain.effect(1).values[omni::delay::kTimeMs] == 20.0F);
}
