// omni-render: plays a recording through a Config, the way the pedal would.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "omni/engine.hpp"
#include "pc/wav.hpp"

namespace {

// Placeholders: nothing has been measured on the Seed3, so passing the Fit
// check here says nothing about real speed.
const omni::PlatformCosts kPlaceholderCosts = {{0.04F, 0.01F, 0.01F}, 0.02F, 0.4F};
// Room in each chain's half for eight of the longest delays.
constexpr std::size_t kPlaceholderDelayFrames = 2 * omni::kMaxEffects * 96000;
constexpr std::size_t kTailFrames = 2 * 48000;

const char* const kUsage =
    "usage: omni-render <config.json> <in.wav> <out.wav> [--strength 0..1] "
    "[--then <config2.json> <seconds>]\n";

// Reads at most `limit` bytes.
bool read_file(const std::string& path, std::size_t limit, std::string& out) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  out.clear();
  char buffer[65536];
  while (out.size() < limit && file) {
    file.read(buffer, static_cast<std::streamsize>(std::min(sizeof buffer, limit - out.size())));
    out.append(buffer, static_cast<std::size_t>(file.gcount()));
  }
  return !file.bad();
}

bool load_config(const std::string& path, omni::Config& config) {
  std::string text;
  if (!read_file(path, omni::kMaxConfigBytes + 1, text)) {
    std::fprintf(stderr, "%s: cannot read the file\n", path.c_str());
    return false;
  }
  const omni::ConfigFault fault = omni::parse_config(text, config);
  if (!fault) return true;

  std::size_t line = 1;
  std::size_t column = 1;
  for (std::size_t i = 0; i < fault.offset && i < text.size(); ++i) {
    if (text[i] == '\n') {
      ++line;
      column = 1;
    } else {
      ++column;
    }
  }
  const auto message = omni::describe(fault.error);
  std::fprintf(stderr, "%s:%zu:%zu: %.*s", path.c_str(), line, column,
               static_cast<int>(message.size()), message.data());
  if (fault.effect != omni::ConfigFault::kNoEffect) {
    std::fprintf(stderr, " (Effect %d)", fault.effect + 1);
  }
  if (!fault.key.empty()) {
    std::fprintf(stderr, " (key \"%.*s\")", static_cast<int>(fault.key.size()), fault.key.data());
  }
  std::fprintf(stderr, "\n");
  return false;
}

bool parse_number(const char* text, double low, double high, double& out) {
  char* end = nullptr;
  out = std::strtod(text, &end);
  return end != text && *end == '\0' && out >= low && out <= high;
}

bool start(omni::Engine& engine, const omni::Config& config) {
  switch (engine.load(config)) {
    case omni::LoadResult::kAccepted: return true;
    case omni::LoadResult::kBusy: std::fprintf(stderr, "%s: still changing\n", config.name); break;
    case omni::LoadResult::kTooMuchProcessor:
      std::fprintf(stderr, "%s: needs more processor than is allowed\n", config.name);
      break;
    case omni::LoadResult::kTooMuchMemory:
      std::fprintf(stderr, "%s: needs more delay memory than there is\n", config.name);
      break;
    case omni::LoadResult::kMismatch:
      std::fprintf(stderr, "%s: the built chain does not read back\n", config.name);
      break;
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> paths;
  double strength = 1.0;
  double then_seconds = 0.0;
  std::string then_path;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--strength" && i + 1 < argc && parse_number(argv[i + 1], 0.0, 1.0, strength)) {
      ++i;
    } else if (arg == "--then" && i + 2 < argc &&
               parse_number(argv[i + 2], 0.0, 1.0e6, then_seconds)) {
      then_path = argv[i + 1];
      i += 2;
    } else if (arg.rfind("--", 0) == 0) {
      std::fputs(kUsage, stderr);
      return 2;
    } else {
      paths.push_back(arg);
    }
  }
  if (paths.size() != 3) {
    std::fputs(kUsage, stderr);
    return 2;
  }

  // Both Configs are checked before anything is rendered or written.
  omni::Config first;
  omni::Config second;
  if (!load_config(paths[0], first)) return 1;
  if (!then_path.empty() && !load_config(then_path, second)) return 1;

  constexpr std::size_t kMaxInputBytes = 256U * 1024U * 1024U;
  std::string bytes;
  if (!read_file(paths[1], kMaxInputBytes + 1, bytes) || bytes.size() > kMaxInputBytes) {
    std::fprintf(stderr, "%s: cannot read the file, or it is over 256 MB\n", paths[1].c_str());
    return 1;
  }
  omni::pc::Audio input;
  const std::string problem = omni::pc::decode_wav(
      reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), input);
  if (!problem.empty()) {
    std::fprintf(stderr, "%s: %s\n", paths[1].c_str(), problem.c_str());
    return 1;
  }
  std::vector<float> audio = omni::pc::resample(input.samples, input.rate, 48000);
  audio.resize(audio.size() + kTailFrames, 0.0F);

  std::size_t change_at = audio.size();
  if (!then_path.empty()) {
    const double frame = then_seconds * 48000.0;
    if (frame >= static_cast<double>(audio.size())) {
      std::fprintf(stderr, "--then: the recording and its tail end before %g s\n", then_seconds);
      return 1;
    }
    change_at = static_cast<std::size_t>(frame);
  }

  std::vector<float> memory(kPlaceholderDelayFrames);
  omni::Engine engine({memory.data(), memory.size()}, kPlaceholderCosts);
  engine.set_strength(static_cast<float>(strength));
  if (!start(engine, first)) return 1;
  // Let the first crossfade and the Strength ramp finish on silence.
  float silence[omni::kMaxBlockFrames] = {};
  for (std::size_t n = 0; n < 2 * omni::kCrossfadeFrames; n += omni::kMaxBlockFrames) {
    float unused[omni::kMaxBlockFrames];
    engine.process(silence, unused, omni::kMaxBlockFrames);
  }

  bool changed = false;
  for (std::size_t at = 0; at < audio.size(); at += omni::kMaxBlockFrames) {
    if (!changed && at >= change_at) {
      if (!start(engine, second)) return 1;
      changed = true;
    }
    const std::size_t frames = std::min(audio.size() - at, omni::kMaxBlockFrames);
    engine.process(&audio[at], &audio[at], frames);
  }

  const std::vector<std::uint8_t> encoded = omni::pc::encode_wav24({48000, audio});
  std::ofstream file(paths[2], std::ios::binary);
  file.write(reinterpret_cast<const char*>(encoded.data()),
             static_cast<std::streamsize>(encoded.size()));
  file.close();
  if (!file) {
    std::fprintf(stderr, "%s: cannot write the file\n", paths[2].c_str());
    return 1;
  }
  float peak = 0.0F;
  for (float x : audio) peak = std::max(peak, x < 0.0F ? -x : x);
  std::printf("%s: %.2f s, peak %.4f of full scale\n", paths[2].c_str(),
              static_cast<double>(audio.size()) / 48000.0, static_cast<double>(peak));
  return 0;
}
