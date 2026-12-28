// omni-render: plays a recording through a Config, the way the pedal would.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "omni/defines.h"
#include "omni/engine.hpp"
#include "pc/wav.hpp"

namespace {

// Placeholders: nothing has been measured on the Seed3, so passing the Fit
// check here says nothing about real speed.
const omni::PlatformCosts kPlaceholderCosts = {
    {OMNI_PC_PLACEHOLDER_COST_DRIVE, OMNI_PC_PLACEHOLDER_COST_EQ, OMNI_PC_PLACEHOLDER_COST_DELAY},
    OMNI_PC_PLACEHOLDER_COST_OVERHEAD,
    OMNI_PC_PLACEHOLDER_COST_LIMIT};

const char* const kUsage =
    "usage: omni-render <config.json> <in.wav> <out.wav> [--strength 0..1] "
    "[--then <config2.json> <seconds>]\n";

// Reads at most `limit` bytes.
bool read_file(const std::string& path, std::size_t limit, std::string& out) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  out.clear();
  char buffer[OMNI_PC_READ_CHUNK_BYTES];
  while (out.size() < limit && file) {
    file.read(buffer, static_cast<std::streamsize>(std::min(sizeof buffer, limit - out.size())));
    out.append(buffer, static_cast<std::size_t>(file.gcount()));
  }
  return !file.bad();
}

bool load_config(const std::string& path, omni::Config& config) {
  std::string text;
  if (!read_file(path, OMNI_CONFIG_MAX_BYTES + 1, text)) {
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

struct Options {
  std::string config;
  std::string input;
  std::string output;
  std::string then_config;  // Empty without --then.
  double then_seconds = 0.0;
  double strength = 1.0;
};

bool parse_options(const std::vector<std::string>& args, Options& out) {
  std::vector<std::string> paths;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::size_t left = args.size() - i - 1;
    if (args[i] == "--strength" && left >= 1 &&
        parse_number(args[i + 1].c_str(), 0.0, 1.0, out.strength)) {
      ++i;
    } else if (args[i] == "--then" && left >= 2 &&
               parse_number(args[i + 2].c_str(), 0.0, OMNI_PC_MAX_CHANGE_SECONDS,
                            out.then_seconds)) {
      out.then_config = args[i + 1];
      i += 2;
    } else if (args[i].rfind("--", 0) == 0) {
      return false;
    } else {
      paths.push_back(args[i]);
    }
  }
  if (paths.size() != 3) return false;
  out.config = paths[0];
  out.input = paths[1];
  out.output = paths[2];
  return true;
}

// The recording at the pedal's sample rate, with a silent tail.
bool load_recording(const std::string& path, std::vector<float>& audio) {
  std::string bytes;
  if (!read_file(path, OMNI_PC_MAX_INPUT_BYTES + 1, bytes) ||
      bytes.size() > OMNI_PC_MAX_INPUT_BYTES) {
    std::fprintf(
        stderr,
        "%s: cannot read the file, or it is over " OMNI_STRINGIZE(OMNI_PC_MAX_INPUT_MB) " MB\n",
        path.c_str());
    return false;
  }
  omni::pc::Audio input;
  const std::string_view problem = omni::pc::decode_wav(
      reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), input);
  if (!problem.empty()) {
    std::fprintf(stderr, "%s: %.*s\n", path.c_str(), static_cast<int>(problem.size()),
                 problem.data());
    return false;
  }
  audio = omni::pc::resample(input.samples, input.rate, OMNI_SAMPLE_RATE_HZ);
  audio.resize(audio.size() + OMNI_PC_TAIL_SECONDS * OMNI_SAMPLE_RATE_HZ, 0.0F);
  return true;
}

// Replaces `audio` with what the pedal would play. `then` may be null.
bool render(const omni::Config& first, const omni::Config* then, const Options& options,
            std::vector<float>& audio) {
  std::size_t change_at = audio.size();
  if (then) {
    const double frame = options.then_seconds * OMNI_SAMPLE_RATE_HZ;
    if (frame >= static_cast<double>(audio.size())) {
      std::fprintf(stderr, "--then: the recording and its tail end before %g s\n",
                   options.then_seconds);
      return false;
    }
    change_at = static_cast<std::size_t>(frame);
  }

  std::vector<float> memory(OMNI_PC_DELAY_FRAMES);
  omni::Engine engine({memory.data(), memory.size()}, kPlaceholderCosts);
  engine.set_strength(static_cast<float>(options.strength));
  if (!start(engine, first)) return false;
  // Let the first crossfade and the Strength ramp finish on silence.
  for (std::size_t n = 0; n < 2 * OMNI_CROSSFADE_FRAMES; n += OMNI_MAX_BLOCK_FRAMES) {
    float silence[OMNI_MAX_BLOCK_FRAMES] = {};
    engine.process(silence, silence, OMNI_MAX_BLOCK_FRAMES);
  }

  bool changed = false;
  for (std::size_t at = 0; at < audio.size(); at += OMNI_MAX_BLOCK_FRAMES) {
    if (!changed && at >= change_at) {
      if (!start(engine, *then)) return false;
      changed = true;
    }
    const std::size_t frames = std::min<std::size_t>(audio.size() - at, OMNI_MAX_BLOCK_FRAMES);
    engine.process(&audio[at], &audio[at], frames);
  }
  return true;
}

bool save(const std::string& path, const std::vector<float>& audio) {
  const std::vector<std::uint8_t> encoded = omni::pc::encode_wav24({OMNI_SAMPLE_RATE_HZ, audio});
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(encoded.data()),
             static_cast<std::streamsize>(encoded.size()));
  file.close();
  if (!file) {
    std::fprintf(stderr, "%s: cannot write the file\n", path.c_str());
    return false;
  }
  float peak = 0.0F;
  for (const float x : audio) peak = std::max(peak, x < 0.0F ? -x : x);
  std::printf("%s: %.2f s, peak %.4f of full scale\n", path.c_str(),
              static_cast<double>(audio.size()) / OMNI_SAMPLE_RATE_HZ, static_cast<double>(peak));
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse_options({argv + std::min(argc, 1), argv + argc}, options)) {
    std::fputs(kUsage, stderr);
    return 2;
  }

  // Both Configs are checked before anything is rendered or written.
  omni::Config first = {};
  omni::Config second = {};
  const bool changes = !options.then_config.empty();
  if (!load_config(options.config, first)) return 1;
  if (changes && !load_config(options.then_config, second)) return 1;

  std::vector<float> audio;
  const bool done = load_recording(options.input, audio) &&
                    render(first, changes ? &second : nullptr, options, audio) &&
                    save(options.output, audio);
  return done ? 0 : 1;
}
