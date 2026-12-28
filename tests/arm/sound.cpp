// Plays build/riff.wav through the example Configs and writes the raw samples.
// Built for the PC and for Arm, so that compare.py can compare the two.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "omni/config.hpp"
#include "omni/engine.hpp"
#include "pc/wav.hpp"

namespace {

const omni::PlatformCosts kFree = {{0.0F, 0.0F, 0.0F}, 0.0F, 1.0F};
const char* const kExamples[] = {"crunchy-echo", "slapback", "thick-lead"};

std::vector<std::uint8_t> read(const std::string& path) {
  std::vector<std::uint8_t> out;
  std::FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) return out;
  std::uint8_t block[512];
  while (const std::size_t count = std::fread(block, 1, sizeof block, file)) {
    out.insert(out.end(), block, block + count);
  }
  std::fclose(file);
  return out;
}

int fail(const char* what) {
  std::printf("sound: cannot use %s\n", what);
  return 1;
}

}  // namespace

int main() {
  omni::pc::Audio riff;
  const std::vector<std::uint8_t> wav = read("build/riff.wav");
  if (!omni::pc::decode_wav(wav.data(), wav.size(), riff).empty()) return fail("build/riff.wav");
  std::vector<float> memory(static_cast<std::size_t>(2 * OMNI_SAMPLE_RATE_HZ));
  omni::Engine engine({memory.data(), memory.size()}, kFree);
  std::FILE* out = std::fopen(OMNI_SOUND_FILE, "wb");
  if (!out) return fail(OMNI_SOUND_FILE);

  // One Config after another without a stop, so the changes are compared too.
  std::size_t at = 0;
  for (const char* example : kExamples) {
    const auto json = read(std::string("examples/") + example + ".json");
    const std::string text(json.begin(), json.end());
    omni::Config config = {};
    if (omni::parse_config(text, config)) return fail(example);
    if (engine.load(config) != omni::LoadResult::kAccepted) return fail(example);
    for (int block = 0; block < 2000; ++block) {
      float samples[OMNI_MAX_BLOCK_FRAMES];
      for (float& sample : samples) sample = riff.samples[at++ % riff.samples.size()];
      engine.process(samples, samples, OMNI_MAX_BLOCK_FRAMES);
      std::fwrite(samples, sizeof samples, 1, out);
    }
  }
  return std::fclose(out) == 0 ? 0 : 1;
}
