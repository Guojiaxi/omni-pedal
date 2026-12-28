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
#include "pc/report.hpp"
#include "pc/wav.hpp"

namespace {

const char* const kUsage =
    "usage: omni-render <config.json> <in.wav> <out.wav> [--strength 0..1] "
    "[--then <config2.json> <seconds>]\n";

bool load_config(const std::string& path, omni::Config& config) {
  std::string text;
  if (!omni::pc::read_file(path, OMNI_CONFIG_MAX_BYTES + 1, text)) {
    std::fprintf(stderr, "%s: cannot read the file\n", path.c_str());
    return false;
  }
  const omni::ConfigFault fault = omni::parse_config(text, config);
  if (!fault) return true;

  omni::pc::print_rejection(
      path, text, {static_cast<std::uint8_t>(fault.error), fault.effect, fault.offset, fault.key});
  return false;
}

bool parse_number(const char* text, double low, double high, double& out) {
  char* end = nullptr;
  out = std::strtod(text, &end);
  return end != text && *end == '\0' && out >= low && out <= high;
}

bool start(omni::Engine& engine, const omni::Config& config) {
  const omni::LoadResult result = engine.load(config);
  if (result == omni::LoadResult::kAccepted) return true;
  const auto message = omni::describe(result);
  std::fprintf(stderr, "%s: %.*s\n", config.name, static_cast<int>(message.size()), message.data());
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
  if (!omni::pc::read_file(path, OMNI_PC_MAX_INPUT_BYTES + 1, bytes) ||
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
  omni::Engine engine({memory.data(), memory.size()}, omni::pc::kPlaceholderCosts);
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
