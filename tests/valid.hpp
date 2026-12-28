// What both fuzzers require of anything that is accepted.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "omni/config.hpp"

#define REQUIRE(condition)                                                          \
  do {                                                                              \
    if (!(condition)) {                                                             \
      std::printf("%s:%d: invariant broken: %s\n", __FILE__, __LINE__, #condition); \
      std::abort();                                                                 \
    }                                                                               \
  } while (false)

// Every Config rule, spelled out again rather than asked of the code under test.
inline void require_valid(const omni::Config& c) {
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
