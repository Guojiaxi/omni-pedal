// Fuzzes parse_config. Works with libFuzzer (-DOMNI_LIBFUZZER) or on its own:
//   fuzz_config [iterations] [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "json.hpp"

namespace {

std::uint64_t g_outcomes[32];

#define REQUIRE(condition)                                                          \
  do {                                                                              \
    if (!(condition)) {                                                             \
      std::printf("%s:%d: invariant broken: %s\n", __FILE__, __LINE__, #condition); \
      std::abort();                                                                 \
    }                                                                               \
  } while (false)

void require_valid(const omni::Config& c) {
  const std::size_t length = strnlen(c.name, sizeof c.name);
  REQUIRE(length >= 1 && length <= OMNI_CONFIG_MAX_NAME_LENGTH);
  for (std::size_t i = 0; i < length; ++i) REQUIRE(c.name[i] >= 0x20 && c.name[i] <= 0x7E);
  REQUIRE(c.layout == omni::LayoutId::kStandard);
  REQUIRE(c.effect_count >= 1 && c.effect_count <= OMNI_CONFIG_MAX_EFFECTS);
  for (int e = 0; e < c.effect_count; ++e) {
    const omni::EffectConfig& effect = c.effects[e];
    REQUIRE(static_cast<std::size_t>(effect.type) < omni::kEffectTypeCount);
    const omni::EffectSpec& s = omni::spec(effect.type);
    for (int p = 0; p < s.param_count; ++p) {
      const float max = s.params[p].limited_by == omni::ParamSpec::kFixedRange
                            ? s.params[p].max
                            : effect.values[s.params[p].limited_by];
      const float min =
          s.params[p].limited_by == omni::ParamSpec::kFixedRange ? s.params[p].min : -max;
      REQUIRE(effect.values[p] >= min && effect.values[p] <= max);
    }
  }
}

bool identical(const omni::Config& a, const omni::Config& b) {
  if (std::strcmp(a.name, b.name) != 0 || a.layout != b.layout ||
      a.effect_count != b.effect_count) {
    return false;
  }
  for (int e = 0; e < a.effect_count; ++e) {
    if (a.effects[e].type != b.effects[e].type) return false;
    const std::size_t bytes = omni::spec(a.effects[e].type).param_count * sizeof(float);
    if (std::memcmp(a.effects[e].values, b.effects[e].values, bytes) != 0) return false;
  }
  return true;
}

}  // namespace

// libFuzzer looks for this name.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  // Exactly sized, so that AddressSanitizer sees a read one byte past the end.
  char* text = new char[size];
  if (size != 0) std::memcpy(text, data, size);

  omni::Config out = {};
  unsigned char untouched[sizeof out];
  std::memset(untouched, 0xA5, sizeof untouched);
  std::memcpy(&out, untouched, sizeof out);

  const omni::ConfigFault fault = omni::parse_config({text, size}, out);
  delete[] text;
  ++g_outcomes[static_cast<int>(fault.error)];

  if (fault) {
    // Every byte has to be as it was, padding included.
    // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison,cert-exp42-c,cert-flp37-c)
    REQUIRE(std::memcmp(&out, untouched, sizeof out) == 0);
    REQUIRE(fault.offset <= size);
    REQUIRE(fault.effect >= omni::ConfigFault::kNoEffect &&
            fault.effect < static_cast<int>(OMNI_CONFIG_MAX_EFFECTS));
  } else {
    require_valid(out);
    const std::string again = emit(out);
    omni::Config second = {};
    REQUIRE(!omni::parse_config(again, second));
    REQUIRE(identical(out, second));
  }
  return 0;
}

#ifndef OMNI_LIBFUZZER
namespace {

struct Random {
  std::uint64_t state;
  std::size_t below(std::size_t bound) {
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return bound != 0 ? static_cast<std::size_t>(state % bound) : 0;
  }
};

const char* const kWords[] = {
    "{",
    "}",
    "[",
    "]",
    ",",
    ":",
    "\"",
    "\\",
    "\\u",
    "\\u0061",
    "\\u0000",
    "\\ud800",
    " ",
    "\n",
    "\"version\"",
    "\"name\"",
    "\"layout\"",
    "\"effects\"",
    "\"type\"",
    "\"standard\"",
    "\"drive\"",
    "\"eq\"",
    "\"delay\"",
    "\"gain\"",
    "\"tone\"",
    "\"level_db\"",
    "\"limit_db\"",
    "\"low_hz\"",
    "\"low_db\"",
    "\"mid_hz\"",
    "\"mid_db\"",
    "\"high_hz\"",
    "\"high_db\"",
    "\"time_ms\"",
    "\"feedback\"",
    "\"mix\"",
    "0",
    "1",
    "-",
    "+",
    ".",
    "e",
    "E",
    "-0",
    "0.95",
    "24",
    "-24",
    "2000",
    "1e999999999",
    "1e-999999999",
    "99999999999999999999999",
    "0.000000000000000000000000000000000000000000001",
    "true",
    "null",
    "NaN",
    "\xEF\xBB\xBF",
    ",\"mix\":0.5",
    "\"type\":\"drive\",",
};

std::string seed_text(Random& random) {
  static const char* const effects[] = {kDriveJson, kEqJson, kDelayJson};
  std::string list = effects[random.below(3)];
  for (std::size_t n = random.below(4) == 0 ? random.below(9) : random.below(2); n > 0; --n) {
    list += std::string(",") + effects[random.below(3)];
  }
  return config_json(list, "seed");
}

void mutate(std::string& text, Random& random) {
  const std::size_t at = random.below(text.size() + 1);
  const std::size_t length = random.below(random.below(8) == 0 ? 400 : 12) + 1;
  const std::string word = kWords[random.below(sizeof kWords / sizeof *kWords)];
  switch (random.below(9)) {
    case 0:  // Flip a bit.
      if (at < text.size()) {
        text[at] =
            static_cast<char>(static_cast<unsigned char>(text[at]) ^ (1U << random.below(8)));
      }
      break;
    case 1: text.insert(at, 1, static_cast<char>(random.below(256))); break;
    case 2: text.erase(at, length); break;
    case 3:  // Splice a piece from elsewhere.
      text.insert(at, text.substr(random.below(text.size() + 1), length));
      break;
    case 4: text.resize(at); break;
    case 5: text.insert(at, word); break;
    case 6: text.replace(at, word.size(), word); break;
    case 7: {  // Swap one number or string for a word.
      const std::size_t colon = text.find(':', at);
      if (colon == std::string::npos) break;
      const std::size_t end = text.find_first_of(",}]", colon);
      text.replace(colon + 1, end == std::string::npos ? 0 : end - colon - 1, word);
      break;
    }
    default:  // Change a digit, which usually keeps the text valid.
      for (std::size_t i = at; i < text.size(); ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
          text[i] = static_cast<char>('0' + random.below(10));
          break;
        }
      }
  }
}

}  // namespace

int main(int argc, char** argv) {
  const unsigned long long iterations = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 100000;
  const unsigned long long seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
  Random random{seed * 0x9E3779B97F4A7C15ULL + 1};
  for (unsigned long long i = 0; i < iterations; ++i) {
    std::string text;
    if (random.below(16) == 0) {
      // Pure noise, sometimes past the size limit.
      text.resize(random.below(random.below(8) == 0 ? 6000 : 200));
      for (char& c : text) c = static_cast<char>(random.below(256));
    } else {
      text = seed_text(random);
      for (std::size_t n = random.below(4); n > 0; --n) mutate(text, random);
    }
    LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    if ((i + 1) % 1000000 == 0) {
      std::printf("%llu inputs\n", i + 1);
      std::fflush(stdout);
    }
  }
  std::printf("fuzz: %llu inputs, seed %llu, no failures\noutcomes:\n", iterations, seed);
  for (int e = 0; e <= static_cast<int>(omni::ConfigError::kOutOfRange); ++e) {
    const auto name = omni::describe(static_cast<omni::ConfigError>(e));
    std::printf("  %10llu  %.*s\n", static_cast<unsigned long long>(g_outcomes[e]),
                static_cast<int>(name.size()), name.data());
  }
}
#endif
