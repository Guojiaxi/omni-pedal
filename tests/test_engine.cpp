#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "check.hpp"
#include "json.hpp"
#include "omni/engine.hpp"
#include "signal.hpp"

using omni::Config;
using omni::LoadResult;

namespace {

constexpr std::size_t kMemoryFrames = 2 * OMNI_CONFIG_MAX_EFFECTS * 96000;
const omni::PlatformCosts kFree = {{0.0F, 0.0F, 0.0F}, 0.0F, 1.0F};

struct Pedal {
  std::vector<float> memory;
  omni::Engine engine;
  explicit Pedal(const omni::PlatformCosts& costs = kFree, std::size_t frames = kMemoryFrames)
      : memory(frames), engine({memory.data(), memory.size()}, costs) {}

  std::vector<float> play(const std::vector<float>& in) {
    std::vector<float> out(in.size());
    for (std::size_t at = 0; at < in.size(); at += OMNI_MAX_BLOCK_FRAMES) {
      const std::size_t n = std::min<std::size_t>(in.size() - at, OMNI_MAX_BLOCK_FRAMES);
      engine.process(in.data() + at, out.data() + at, n);
    }
    return out;
  }
};

Config config_of(const std::string& effects) {
  Config config{};
  CHECK(!omni::parse_config(config_json(effects), config));
  return config;
}

std::string drive_json(const char* gain, const char* tone, const char* level) {
  return std::string("{\"type\":\"drive\",\"gain\":") + gain + ",\"tone\":" + tone +
         ",\"level_db\":" + level + "}";
}

float peak(const std::vector<float>& x) {
  float top = 0.0F;
  for (const float v : x) top = std::max(top, std::fabs(v));
  return top;
}

double largest_jump(const std::vector<float>& x, std::size_t from, std::size_t to) {
  double top = 0.0;
  for (std::size_t n = from + 1; n < to; ++n) {
    top = std::max(top, std::fabs(static_cast<double>(x[n]) - static_cast<double>(x[n - 1])));
  }
  return top;
}

// The cap is defined on the RMS of the last 50 ms. Returns the samples at which
// that RMS is over -20 dBFS: how many in a row at worst, and the last one.
struct Excess {
  std::size_t longest = 0;
  std::size_t last = 0;
};
Excess over_average_cap(const std::vector<float>& x) {
  constexpr std::size_t kWindow = 2400;
  double sum = 0.0;
  std::size_t run = 0;
  Excess excess;
  for (std::size_t n = 0; n < x.size(); ++n) {
    sum += static_cast<double>(x[n]) * static_cast<double>(x[n]);
    if (n >= kWindow)
      sum -= static_cast<double>(x[n - kWindow]) * static_cast<double>(x[n - kWindow]);
    if (std::sqrt(std::max(sum, 0.0) / kWindow) > 0.1 * (1.0 + 1e-4)) {
      run += 1;
      excess.longest = std::max(excess.longest, run);
      excess.last = n;
    } else {
      run = 0;
    }
  }
  return excess;
}

const float kPeakLimit = static_cast<float>(std::pow(10.0, -6.0 / 20.0)) + 1e-6F;

}  // namespace

TEST(output_equals_input_before_the_first_load) {
  Pedal pedal;
  pedal.engine.set_strength(0.3F);
  const auto in = sine(220.0, 0.1, 9600);
  CHECK(pedal.play(in) == in);
}

TEST(sound_under_both_caps_is_bit_identical) {
  // -23 dBFS RMS, then silence, then short bursts that peak just under -6 dBFS.
  auto in = sine(220.0, 0.1, 24000);
  in.resize(48000, 0.0F);
  for (std::size_t n = 30000; n < 30024; ++n) in[n] = n % 2 != 0 ? 0.5F : -0.5F;
  Pedal pedal;
  CHECK(pedal.play(in) == in);
}

TEST(strength_zero_is_the_clean_sound) {
  Pedal pedal;
  const Config config = config_of(drive_json("0.8", "0.5", "-6") + "," + kDelayJson + "," +
                                  drive_json("0.2", "0.9", "0"));
  pedal.engine.set_strength(0.0F);
  CHECK(pedal.engine.load(config) == LoadResult::kAccepted);
  pedal.play(std::vector<float>(4800, 0.0F));
  const auto in = sine(220.0, 0.1, 48000);
  const auto out = pedal.play(in);
  constexpr std::size_t kLatency = 24;  // Two drives.
  double difference = 0.0;
  double clean = 0.0;
  for (std::size_t n = kLatency; n < in.size(); ++n) {
    const double d = static_cast<double>(out[n]) - static_cast<double>(in[n - kLatency]);
    difference += d * d;
    clean += static_cast<double>(in[n - kLatency]) * static_cast<double>(in[n - kLatency]);
  }
  CHECK(10.0 * std::log10(difference / clean + 1e-30) < -80.0);
}

TEST(strength_one_is_fully_wet_and_moves_without_steps) {
  const Config quiet = config_of(drive_json("0", "1", "-24"));
  Pedal pedal;
  CHECK(pedal.engine.load(quiet) == LoadResult::kAccepted);
  pedal.play(std::vector<float>(4800, 0.0F));
  const std::vector<float> dc(4800, 0.1F);
  const float wet = pedal.play(dc).back();
  const float shaped = 0.1F * (27.0F + 0.01F) / (27.0F + 0.09F);
  CHECK(std::fabs(wet - shaped * 0.0630957F) < 1e-5F);  // -24 dB

  pedal.engine.set_strength(0.0F);
  const auto down = pedal.play(dc);
  CHECK(down.back() == 0.1F);
  CHECK(largest_jump(down, 0, down.size()) < 0.1 / 400.0);
  pedal.engine.set_strength(1.0F);
  CHECK(pedal.play(dc).back() == wet);
}

TEST(changing_configs_in_silence_stays_silent) {
  Pedal pedal;
  CHECK(pedal.engine.load(config_of(drive_json("1", "1", "12"))) == LoadResult::kAccepted);
  CHECK(peak(pedal.play(std::vector<float>(4800, 0.0F))) < 0.001F);
  CHECK(pedal.engine.load(config_of(kEqJson + std::string(",") + kDelayJson)) ==
        LoadResult::kAccepted);
  CHECK(peak(pedal.play(std::vector<float>(4800, 0.0F))) < 0.001F);  // -60 dBFS
  CHECK(!pedal.engine.changing());
}

TEST(changing_configs_on_a_steady_note_does_not_jump) {
  const std::string configs[] = {
      drive_json("0.3", "0.4", "-12"),
      kEqJson,
      R"({"type":"delay","time_ms":35,"feedback":0.5,"mix":0.5})",
      drive_json("0", "1", "-6") + "," + kDelayJson,
  };
  const auto note = sine(196.0, 0.05, 96000);
  constexpr std::size_t kChange = 48000;  // A multiple of the block size.
  constexpr std::size_t kEnd = kChange + OMNI_CROSSFADE_FRAMES;
  for (const auto& a : configs) {
    for (const auto& b : configs) {
      const auto alone = [&](const std::string& effects) {
        Pedal pedal;
        CHECK(pedal.engine.load(config_of(effects)) == LoadResult::kAccepted);
        return pedal.play(note);
      };
      const auto from = alone(a);
      const auto to = alone(b);

      Pedal pedal;
      CHECK(pedal.engine.load(config_of(a)) == LoadResult::kAccepted);
      auto out = pedal.play({note.begin(), note.begin() + kChange});
      CHECK(pedal.engine.load(config_of(b)) == LoadResult::kAccepted);
      const auto rest = pedal.play({note.begin() + kChange, note.end()});
      out.insert(out.end(), rest.begin(), rest.end());

      // The two outputs that are crossfaded are the running chain's and the new
      // chain's, which starts empty at the change.
      const Config next = config_of(b);
      std::vector<float> memory(omni::Chain::delay_frames(next));
      omni::Chain chain;
      chain.configure(next, {memory.data(), memory.size()});
      std::vector<float> fresh(note.begin() + kChange, note.begin() + kEnd);
      const std::vector<float> wet(OMNI_MAX_BLOCK_FRAMES, 1.0F);
      for (std::size_t at = 0; at < fresh.size(); at += OMNI_MAX_BLOCK_FRAMES) {
        chain.process(&fresh[at], &fresh[at], wet.data(), OMNI_MAX_BLOCK_FRAMES);
      }
      double difference = 0.0;
      for (std::size_t n = kChange; n < kEnd; ++n) {
        difference = std::max(difference, std::fabs(static_cast<double>(from[n]) -
                                                    static_cast<double>(fresh[n - kChange])));
      }
      const double alone_jump =
          std::max(largest_jump(from, 4800, from.size()), largest_jump(to, 4800, to.size()));
      const double slope = difference / static_cast<double>(OMNI_CROSSFADE_FRAMES);
      CHECK(largest_jump(out, kChange - 1, note.size()) <= alone_jump + slope);
    }
  }
}

TEST(load_while_changing_is_busy_and_disturbs_nothing) {
  const Config first = config_of(kEqJson);
  const Config second = config_of(kDelayJson);
  const auto note = sine(196.0, 0.05, 480);
  Pedal pedal;
  Pedal reference;
  CHECK(pedal.engine.load(first) == LoadResult::kAccepted);
  CHECK(reference.engine.load(first) == LoadResult::kAccepted);
  CHECK(pedal.engine.changing());
  CHECK(pedal.engine.load(second) == LoadResult::kBusy);  // Before any audio ran.
  CHECK(pedal.play(note) == reference.play(note));        // Half way through.
  CHECK(pedal.engine.load(second) == LoadResult::kBusy);
  CHECK(pedal.play(note) == reference.play(note));
  CHECK(!pedal.engine.changing());
  CHECK(pedal.engine.load(second) == LoadResult::kAccepted);
}

TEST(a_config_that_does_not_fit_changes_nothing) {
  const omni::PlatformCosts costs = {{0.25F, 0.125F, 0.0625F}, 0.125F, 0.5F};
  const std::string drive = drive_json("0", "1", "0");
  Pedal pedal(costs, 2 * 24000);
  Pedal reference(costs, 2 * 24000);
  const Config fits = config_of(drive + "," + kEqJson);  // Exactly the limit.
  CHECK(pedal.engine.load(fits) == LoadResult::kAccepted);
  CHECK(reference.engine.load(fits) == LoadResult::kAccepted);
  const auto note = sine(196.0, 0.05, 4800);
  CHECK(pedal.play(note) == reference.play(note));
  std::string two_drives = drive;
  two_drives.append(",").append(drive);
  CHECK(pedal.engine.load(config_of(two_drives)) == LoadResult::kTooMuchProcessor);
  CHECK(pedal.engine.load(config_of(R"({"type":"delay","time_ms":501,"feedback":0,"mix":1})")) ==
        LoadResult::kTooMuchMemory);
  CHECK(!pedal.engine.changing());
  CHECK(pedal.play(note) == reference.play(note));
  CHECK(pedal.engine.load(config_of(R"({"type":"delay","time_ms":500,"feedback":0,"mix":1})")) ==
        LoadResult::kAccepted);
}

TEST(cap_holds_after_a_sudden_loud_signal) {
  struct Signal {
    const char* name;
    double hz;
    double amplitude;
    bool square;
  };
  for (const Signal s :
       {Signal{"full-scale sine", 220.0, 1.0, false}, Signal{"full-scale square", 82.0, 1.0, true},
        Signal{"2 dB over the cap", 220.0, 0.178, false}, Signal{"low note", 41.0, 1.0, false},
        Signal{"huge", 1000.0, 1000.0, true}}) {
    auto in = sine(s.hz, s.amplitude, 96000);
    if (s.square) {
      for (float& x : in) x = static_cast<float>(x < 0.0F ? -s.amplitude : s.amplitude);
    }
    std::vector<float> step(4800, 0.0F);
    step.insert(step.end(), in.begin(), in.end());
    Pedal pedal;
    const auto out = pedal.play(step);
    const Excess excess = over_average_cap(out);
    std::printf("cap, %s: average over for %.1f ms, peak %.2f dBFS\n", s.name,
                static_cast<double>(excess.longest) / 48.0, db(static_cast<double>(peak(out))));
    CHECK(peak(out) <= kPeakLimit);
    CHECK(excess.longest <= 4800);
    CHECK(excess.last < 4800 + 4800);  // Nothing later than 100 ms after the change.
  }
}

TEST(cap_holds_from_the_quietest_config_to_the_loudest) {
  const std::string quiet_eq =
      R"({"type":"eq","limit_db":24,"low_hz":500,"low_db":-24,"mid_hz":1000,"mid_db":-24,"high_hz":1500,"high_db":-24})";
  const std::string loud_eq =
      R"({"type":"eq","limit_db":24,"low_hz":500,"low_db":24,"mid_hz":220,"mid_db":24,"high_hz":1500,"high_db":24})";
  const std::string loud_drive = drive_json("1", "1", "12");
  const std::string loud_delay = R"({"type":"delay","time_ms":20,"feedback":0.95,"mix":0.5})";
  std::string quiet = drive_json("0", "0", "-24");
  std::string eight_eqs = loud_eq;
  for (int i = 1; i < 8; ++i) {
    quiet += "," + quiet_eq;
    eight_eqs += "," + loud_eq;
  }
  const std::string loudest[] = {
      loud_drive + "," + loud_eq + "," + loud_delay,
      loud_eq + "," + loud_eq + "," + loud_delay + "," + loud_drive,
      eight_eqs,
  };
  for (const auto& loud : loudest) {
    auto in = sine(220.0, 1.0, 144000);
    Pedal pedal;
    CHECK(pedal.engine.load(config_of(quiet)) == LoadResult::kAccepted);
    auto out = pedal.play({in.begin(), in.begin() + 48000});
    CHECK(pedal.engine.load(config_of(loud)) == LoadResult::kAccepted);
    const auto rest = pedal.play({in.begin() + 48000, in.end()});
    out.insert(out.end(), rest.begin(), rest.end());
    const Excess excess = over_average_cap(out);
    std::printf("cap, quietest to loudest: average over for %.1f ms, peak %.2f dBFS\n",
                static_cast<double>(excess.longest) / 48.0, db(static_cast<double>(peak(out))));
    CHECK(peak(out) <= kPeakLimit);
    CHECK(excess.longest <= 4800);
    CHECK(excess.last < 48000 + OMNI_CROSSFADE_FRAMES + 4800);
  }
}

// Feedback makes a held note grow for about a second, so a cap that only follows
// the level stays slightly behind it all that time.
TEST(cap_holds_while_echoes_build_up) {
  const std::string echo = R"({"type":"delay","time_ms":50,"feedback":0.9,"mix":0.5})";
  std::string eight = echo;
  for (int i = 1; i < 8; ++i) eight += "," + echo;
  struct Case {
    std::string effects;
    double amplitude;
  };
  for (const Case& c : {Case{R"({"type":"delay","time_ms":20,"feedback":0.95,"mix":0.5})", 1.0},
                        Case{eight, 0.001}}) {
    for (const double hz : {82.0, 1000.0, 3000.0}) {
      Pedal pedal;
      CHECK(pedal.engine.load(config_of(c.effects)) == LoadResult::kAccepted);
      const Excess excess = over_average_cap(pedal.play(sine(hz, c.amplitude, 144000)));
      CHECK(excess.longest <= 4800);
    }
  }
}

TEST(cap_releases_to_bit_identical_sound) {
  Pedal pedal;
  pedal.play(sine(220.0, 1.0, 48000));
  const auto soft = sine(220.0, 0.05, 192000);
  const auto out = pedal.play(soft);
  CHECK(std::equal(out.end() - 48000, out.end(), soft.end() - 48000));
}

#ifndef OMNI_NO_THREADS
TEST(load_and_process_on_two_threads) {
  const Config configs[] = {
      config_of(drive_json("0.5", "0.5", "0") + "," + kDelayJson),
      config_of(kEqJson),
      config_of(kDelayJson + std::string(",") + kDelayJson),
  };
  Pedal pedal;
  std::atomic<bool> done{false};
  std::atomic<bool> bad{false};
  std::thread audio([&] {
    float block[OMNI_MAX_BLOCK_FRAMES];
    const auto note = sine(196.0, 0.3, OMNI_MAX_BLOCK_FRAMES);
    while (!done.load()) {
      pedal.engine.process(note.data(), block, OMNI_MAX_BLOCK_FRAMES);
      for (const float v : block) {
        if (!(std::fabs(v) <= kPeakLimit)) bad.store(true);
      }
    }
  });
  for (int accepted = 0; accepted < 200;) {
    pedal.engine.set_strength(static_cast<float>(accepted % 3) * 0.5F);
    const LoadResult result = pedal.engine.load(configs[accepted % 3]);
    if (result == LoadResult::kAccepted) {
      ++accepted;
    } else {
      CHECK(result == LoadResult::kBusy);
      std::this_thread::yield();
    }
  }
  done.store(true);
  audio.join();
  CHECK(!bad.load());
}
#endif

TEST(memory_report) {
  Config config = config_of(drive_json("0.7", "0.4", "-6") + "," + kEqJson + "," + kDelayJson);
  // The Arm C library's printf does not know %zu.
  const auto count = [](std::size_t size) { return static_cast<unsigned long>(size); };
  std::printf(
      "sizeof(Config) %lu, sizeof(Engine) %lu, sizeof(Chain) %lu; delay memory for the design "
      "example: %lu floats per chain\n",
      count(sizeof(Config)), count(sizeof(omni::Engine)), count(sizeof(omni::Chain)),
      count(omni::Chain::delay_frames(config)));
}
