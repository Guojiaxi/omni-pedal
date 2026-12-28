#pragma once

#include <cstdio>
#include <string>

#include "omni/config.hpp"

inline const char* const kDriveJson = R"({"type":"drive","gain":0.5,"tone":0.5,"level_db":0})";
inline const char* const kEqJson =
    R"({"type":"eq","limit_db":12,"low_hz":100,"low_db":-3,"mid_hz":800,"mid_db":4,"high_hz":5000,"high_db":2})";
inline const char* const kDelayJson = R"({"type":"delay","time_ms":350,"feedback":0.3,"mix":0.4})";

inline std::string config_json(const std::string& effects, const std::string& name = "test") {
  return "{\"version\":1,\"name\":\"" + name + "\",\"layout\":\"standard\",\"effects\":[" +
         effects + "]}";
}

// Nine significant digits are enough to name any float exactly.
inline std::string emit(const omni::Config& config) {
  std::string name;
  for (const char* c = config.name; *c != '\0'; ++c) {
    if (*c == '"' || *c == '\\') name += '\\';
    name += *c;
  }
  std::string effects;
  for (int e = 0; e < config.effect_count; ++e) {
    const omni::EffectConfig& effect = config.effects[e];
    const omni::EffectSpec& s = omni::spec(effect.type);
    effects += std::string(e != 0 ? "," : "") + "{\"type\":\"" + std::string(s.type) + "\"";
    for (int p = 0; p < s.param_count; ++p) {
      char number[32];
      std::snprintf(number, sizeof number, "%.9g", static_cast<double>(effect.values[p]));
      effects += ",\"" + std::string(s.params[p].key) + "\":" + number;
    }
    effects += '}';
  }
  return config_json(effects, name);
}
