#include "omni/config.hpp"

namespace omni {
namespace {

constexpr EffectSpec kSpecs[kEffectTypeCount] = {
    {"drive",
     drive::kCount,
     {{"gain", 0.0F, 1.0F}, {"tone", 0.0F, 1.0F}, {"level_db", -24.0F, 12.0F}}},
    {"eq",
     eq::kCount,
     {{"limit_db", 1.0F, 24.0F},
      {"low_hz", 40.0F, 500.0F},
      {"low_db", -24.0F, 24.0F, eq::kLimitDb},
      {"mid_hz", 200.0F, 4000.0F},
      {"mid_db", -24.0F, 24.0F, eq::kLimitDb},
      {"high_hz", 1500.0F, 10000.0F},
      {"high_db", -24.0F, 24.0F, eq::kLimitDb}}},
    {"delay",
     delay::kCount,
     {{"time_ms", 20.0F, 2000.0F}, {"feedback", 0.0F, 0.95F}, {"mix", 0.0F, 1.0F}}},
};

}  // namespace

const EffectSpec& spec(EffectType type) { return kSpecs[static_cast<std::size_t>(type)]; }

std::string_view describe(ConfigError error) {
  switch (error) {
    case ConfigError::kNone: return "the Config is valid";
    case ConfigError::kTooLarge: return "the Config is larger than 4 KB";
    case ConfigError::kSyntax: return "the Config is not valid JSON";
    case ConfigError::kTrailingData: return "there is text after the closing brace";
    case ConfigError::kWrongType: return "a value has the wrong type";
    case ConfigError::kUnknownKey: return "a key is unknown";
    case ConfigError::kRepeatedKey: return "a key is repeated";
    case ConfigError::kMissingKey: return "a key is missing";
    case ConfigError::kUnsupportedVersion: return "the version is not 1";
    case ConfigError::kBadName: return "the name is not 1 to 32 printable ASCII characters";
    case ConfigError::kUnknownLayout: return "Omni has no Layout of that name";
    case ConfigError::kUnknownEffect: return "Omni has no Effect of that type";
    case ConfigError::kNoEffects: return "the list of Effects is empty";
    case ConfigError::kTooManyEffects: return "there are more than 8 Effects";
    case ConfigError::kOutOfRange: return "a number is outside its range";
  }
  return "unknown error";
}

}  // namespace omni
