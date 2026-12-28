#include <algorithm>

#include "omni/config.hpp"

namespace omni {
namespace {

constexpr EffectSpec kSpecs[kEffectTypeCount] = {
    {"drive",
     drive::kCount,
     {{"gain", OMNI_DRIVE_GAIN_MIN, OMNI_DRIVE_GAIN_MAX},
      {"tone", OMNI_DRIVE_TONE_MIN, OMNI_DRIVE_TONE_MAX},
      {"level_db", OMNI_DRIVE_LEVEL_DB_MIN, OMNI_DRIVE_LEVEL_DB_MAX}}},
    {"eq",
     eq::kCount,
     {{"limit_db", OMNI_EQ_LIMIT_DB_MIN, OMNI_EQ_LIMIT_DB_MAX},
      {"low_hz", OMNI_EQ_LOW_HZ_MIN, OMNI_EQ_LOW_HZ_MAX},
      {"low_db", -OMNI_EQ_LIMIT_DB_MAX, OMNI_EQ_LIMIT_DB_MAX, eq::kLimitDb},
      {"mid_hz", OMNI_EQ_MID_HZ_MIN, OMNI_EQ_MID_HZ_MAX},
      {"mid_db", -OMNI_EQ_LIMIT_DB_MAX, OMNI_EQ_LIMIT_DB_MAX, eq::kLimitDb},
      {"high_hz", OMNI_EQ_HIGH_HZ_MIN, OMNI_EQ_HIGH_HZ_MAX},
      {"high_db", -OMNI_EQ_LIMIT_DB_MAX, OMNI_EQ_LIMIT_DB_MAX, eq::kLimitDb}}},
    {"delay",
     delay::kCount,
     {{"time_ms", OMNI_DELAY_TIME_MS_MIN, OMNI_DELAY_TIME_MS_MAX},
      {"feedback", OMNI_DELAY_FEEDBACK_MIN, OMNI_DELAY_FEEDBACK_MAX},
      {"mix", OMNI_DELAY_MIX_MIN, OMNI_DELAY_MIX_MAX}}},
};

}  // namespace

const EffectSpec& spec(EffectType type) { return kSpecs[static_cast<std::size_t>(type)]; }

bool in_range(const EffectConfig& effect, std::size_t param) {
  const ParamSpec& rule = spec(effect.type).params[param];
  const bool fixed = rule.limited_by == ParamSpec::kFixedRange;
  const float max = fixed ? rule.max : effect.values[rule.limited_by];
  const float min = fixed ? rule.min : -max;
  const float value = effect.values[param];
  // Written so that a value that is not a number fails.
  return value >= min && value <= max;
}

bool valid_name(std::string_view name) {
  if (name.empty() || name.size() > OMNI_CONFIG_MAX_NAME_LENGTH) return false;
  return std::all_of(name.begin(), name.end(), [](char c) {
    return c >= OMNI_ASCII_FIRST_PRINTABLE && c <= OMNI_ASCII_LAST_PRINTABLE;
  });
}

std::string_view describe(ConfigError error) {
  switch (error) {
    case ConfigError::kNone: return "the Config is valid";
    case ConfigError::kTooLarge:
      return "the Config is larger than " OMNI_STRINGIZE(OMNI_CONFIG_MAX_KB) " KB";
    case ConfigError::kSyntax: return "the Config is not valid JSON";
    case ConfigError::kTrailingData: return "there is text after the closing brace";
    case ConfigError::kWrongType: return "a value has the wrong type";
    case ConfigError::kUnknownKey: return "a key is unknown";
    case ConfigError::kRepeatedKey: return "a key is repeated";
    case ConfigError::kMissingKey: return "a key is missing";
    case ConfigError::kUnsupportedVersion:
      return "the version is not " OMNI_STRINGIZE(OMNI_CONFIG_VERSION);
    case ConfigError::kBadName:
      return "the name is not 1 to " OMNI_STRINGIZE(
          OMNI_CONFIG_MAX_NAME_LENGTH) " printable ASCII characters";
    case ConfigError::kUnknownLayout: return "Omni has no Layout of that name";
    case ConfigError::kUnknownEffect: return "Omni has no Effect of that type";
    case ConfigError::kNoEffects: return "the list of Effects is empty";
    case ConfigError::kTooManyEffects:
      return "there are more than " OMNI_STRINGIZE(OMNI_CONFIG_MAX_EFFECTS) " Effects";
    case ConfigError::kOutOfRange: return "a number is outside its range";
  }
  return "unknown error";
}

}  // namespace omni
