#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace omni {

inline constexpr std::size_t kMaxConfigBytes = 4096;
inline constexpr std::size_t kMaxNameLength = 32;
inline constexpr std::size_t kMaxEffects = 8;
inline constexpr std::size_t kMaxParams = 7;

enum class EffectType : std::uint8_t { kDrive, kEq, kDelay };
inline constexpr std::size_t kEffectTypeCount = 3;

// Indices into EffectConfig::values, in the same order as the EffectSpec.
namespace drive { enum Param : std::uint8_t { kGain, kTone, kLevelDb, kCount }; }
namespace eq {
enum Param : std::uint8_t { kLimitDb, kLowHz, kLowDb, kMidHz, kMidDb, kHighHz, kHighDb, kCount };
}
namespace delay { enum Param : std::uint8_t { kTimeMs, kFeedback, kMix, kCount }; }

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
  ParamSpec params[kMaxParams];
};

// The only place that names an Effect's parameters and ranges. The parser,
// status reports and tools all read it.
const EffectSpec& spec(EffectType type);

struct EffectConfig {
  EffectType type;
  float values[kMaxParams];
};

enum class LayoutId : std::uint8_t { kStandard };

struct Config {
  char name[kMaxNameLength + 1];
  LayoutId layout;
  std::uint8_t effect_count;
  EffectConfig effects[kMaxEffects];
};

enum class ConfigError : std::uint8_t {
  kNone,
  kTooLarge,
  kSyntax,
  kTrailingData,
  kWrongType,
  kUnknownKey,
  kRepeatedKey,
  kMissingKey,
  kUnsupportedVersion,
  kBadName,
  kUnknownLayout,
  kUnknownEffect,
  kNoEffects,
  kTooManyEffects,
  kOutOfRange,
};

struct ConfigFault {
  static constexpr std::int8_t kNoEffect = -1;

  ConfigError error = ConfigError::kNone;
  std::uint16_t offset = 0;         // Byte in the text where the fault was found.
  std::int8_t effect = kNoEffect;   // Position in the chain, from 0.
  std::string_view key = {};        // Known key at fault. Never points into the text.

  explicit operator bool() const { return error != ConfigError::kNone; }
};

// Checks the text against every rule in docs/design.md, "Config". Writes `out`
// only on success. Safe for any input: no recursion, no heap, no reads outside
// `text`.
ConfigFault parse_config(std::string_view text, Config& out);

// A short sentence for the screen or a Link reply.
std::string_view describe(ConfigError error);

}  // namespace omni
