#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "omni/defines.h"

namespace omni {

// Travels over Links and is saved: see docs/messages.md. Never renumber it.
enum class EffectType : std::uint8_t { kDrive = 0, kEq = 1, kDelay = 2 };
inline constexpr std::size_t kEffectTypeCount = 3;

// Indices into EffectConfig::values, in the same order as the EffectSpec.
namespace drive {
enum Param : std::uint8_t { kGain, kTone, kLevelDb, kCount };
}
namespace eq {
enum Param : std::uint8_t { kLimitDb, kLowHz, kLowDb, kMidHz, kMidDb, kHighHz, kHighDb, kCount };
}
namespace delay {
enum Param : std::uint8_t { kTimeMs, kFeedback, kMix, kCount };
}

struct ParamSpec {
  static constexpr std::int8_t kFixedRange = -1;

  std::string_view key;
  float min;
  float max;
  // Index of a parameter whose value v narrows this range to [-v, v].
  std::int8_t limited_by = kFixedRange;
};

struct EffectSpec {
  std::string_view type;
  std::uint8_t param_count;
  ParamSpec params[OMNI_EFFECT_MAX_PARAMS];
};

// The only place that names an Effect's parameters and ranges. The parser,
// status reports and tools all read it.
const EffectSpec& spec(EffectType type);

struct EffectConfig {
  EffectType type;
  float values[OMNI_EFFECT_MAX_PARAMS];
};

// Travels over Links and is saved: see docs/messages.md. Never renumber it.
enum class LayoutId : std::uint8_t { kStandard = 0 };

struct Config {
  char name[OMNI_CONFIG_MAX_NAME_LENGTH + 1];
  LayoutId layout;
  std::uint8_t effect_count;
  EffectConfig effects[OMNI_CONFIG_MAX_EFFECTS];
};

// Travels over Links: see docs/messages.md. Never renumber it.
enum class ConfigError : std::uint8_t {
  kNone = 0,
  kTooLarge = 1,
  kSyntax = 2,
  kTrailingData = 3,
  kWrongType = 4,
  kUnknownKey = 5,
  kRepeatedKey = 6,
  kMissingKey = 7,
  kUnsupportedVersion = 8,
  kBadName = 9,
  kUnknownLayout = 10,
  kUnknownEffect = 11,
  kNoEffects = 12,
  kTooManyEffects = 13,
  kOutOfRange = 14,
};

struct ConfigFault {
  static constexpr std::int8_t kNoEffect = -1;

  ConfigError error = ConfigError::kNone;
  std::uint16_t offset = 0;        // Byte in the text where the fault was found.
  std::int8_t effect = kNoEffect;  // Position in the chain, from 0.
  std::string_view key;            // Known key at fault. Never points into the text.

  explicit operator bool() const { return error != ConfigError::kNone; }
};

// The range rule for one value of an Effect: the fixed range, or the range that
// `limited_by` narrows it to. False for anything that is not a finite number.
bool in_range(const EffectConfig& effect, std::size_t param);

// 1 to OMNI_CONFIG_MAX_NAME_LENGTH printable ASCII characters.
bool valid_name(std::string_view name);

// Checks the text against every rule in docs/design.md, "Config". Writes `out`
// only on success. Safe for any input: no recursion, no heap, no reads outside
// `text`.
ConfigFault parse_config(std::string_view text, Config& out);

// A short sentence for the screen or a Link reply.
std::string_view describe(ConfigError error);

}  // namespace omni
