#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "check.hpp"
#include "json.hpp"

using omni::Config;
using omni::ConfigError;
using omni::ConfigFault;
using omni::parse_config;

namespace {

ConfigFault fault_of(const std::string& text) {
  Config out;
  return parse_config(text, out);
}
ConfigError error_of(const std::string& text) { return fault_of(text).error; }
bool accepts(const std::string& text) { return error_of(text) == ConfigError::kNone; }

std::string replace(std::string text, const std::string& from, const std::string& to) {
  const auto at = text.find(from);
  CHECK(at != std::string::npos);
  if (at != std::string::npos) text.replace(at, from.size(), to);
  return text;
}

const std::string kGood = config_json(kDriveJson);

std::string with_gain(const std::string& number) {
  return replace(kGood, "\"gain\":0.5", "\"gain\":" + number);
}

}  // namespace

TEST(parses_the_design_example) {
  const std::string text = R"({
  "version": 1,
  "name": "Crunchy echo",
  "layout": "standard",
  "effects": [
    { "type": "drive", "gain": 0.7, "tone": 0.4, "level_db": -6 },
    { "type": "eq", "limit_db": 12, "low_hz": 100, "low_db": -3, "mid_hz": 800, "mid_db": 4, "high_hz": 5000, "high_db": 2 },
    { "type": "delay", "time_ms": 350, "feedback": 0.3, "mix": 0.4 }
  ]
})";
  Config c;
  CHECK(!parse_config(text, c));
  CHECK(std::strcmp(c.name, "Crunchy echo") == 0);
  CHECK(c.layout == omni::LayoutId::kStandard);
  CHECK(c.effect_count == 3);
  CHECK(c.effects[0].type == omni::EffectType::kDrive);
  CHECK(c.effects[0].values[omni::drive::kGain] == 0.7F);
  CHECK(c.effects[0].values[omni::drive::kLevelDb] == -6.0F);
  CHECK(c.effects[1].values[omni::eq::kMidHz] == 800.0F);
  CHECK(c.effects[1].values[omni::eq::kHighDb] == 2.0F);
  CHECK(c.effects[2].values[omni::delay::kTimeMs] == 350.0F);
  CHECK(c.effects[2].values[omni::delay::kMix] == 0.4F);
}

TEST(keys_may_come_in_any_order) {
  const std::string text =
      R"({"effects":[{"level_db":1,"tone":0.25,"gain":0.75,"type":"drive"}],"layout":"standard","name":"n","version":1})";
  Config c;
  CHECK(!parse_config(text, c));
  CHECK(c.effects[0].values[omni::drive::kGain] == 0.75F);
  CHECK(c.effects[0].values[omni::drive::kTone] == 0.25F);
  CHECK(c.effects[0].values[omni::drive::kLevelDb] == 1.0F);
  // limit_db after the bands it narrows, type after everything.
  CHECK(accepts(config_json(
      R"({"low_db":5,"mid_db":0,"high_db":-5,"low_hz":100,"mid_hz":800,"high_hz":5000,"limit_db":5,"type":"eq"})")));
}

TEST(invalid_json_is_rejected) {
  CHECK(error_of("") == ConfigError::kSyntax);
  CHECK(error_of("{") == ConfigError::kSyntax);
  CHECK(error_of(kGood.substr(0, kGood.size() - 1)) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"version\":1,", "\"version\":1,,")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "}]}", "},]}")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "]}", "],}")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"name\"", "name")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"test\"", "'test'")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"test\"", "\"te\nst\"")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"test\"", "\"te\\qst\"")) == ConfigError::kSyntax);
  CHECK(error_of(replace(kGood, "\"test\"", "\"te\\u12\"")) == ConfigError::kSyntax);
  CHECK(error_of("\xEF\xBB\xBF" + kGood) == ConfigError::kSyntax);
  CHECK(error_of("/**/" + kGood) == ConfigError::kSyntax);
  CHECK(accepts(" \t\r\n" + kGood + " \t\r\n"));
}

TEST(anything_after_the_closing_brace_is_rejected) {
  CHECK(error_of(kGood + "x") == ConfigError::kTrailingData);
  CHECK(error_of(kGood + "{}") == ConfigError::kTrailingData);
  CHECK(error_of(kGood + std::string(1, '\0')) == ConfigError::kTrailingData);
  CHECK(accepts(kGood + "\n"));
}

TEST(size_limit_is_4096_bytes) {
  const std::string full = kGood + std::string(4096 - kGood.size(), ' ');
  CHECK(accepts(full));
  CHECK(error_of(full + " ") == ConfigError::kTooLarge);
}

TEST(version_must_equal_one) {
  for (const char* good : {"1", "1.0", "1e0", "10e-1", "0.1E+1", "1.000000000000000000000000"}) {
    CHECK(accepts(replace(kGood, "\"version\":1", std::string("\"version\":") + good)));
  }
  for (const char* bad : {"2", "0", "-1", "1.5", "1.00000000000000000000001", "1e400"}) {
    CHECK(error_of(replace(kGood, "\"version\":1", std::string("\"version\":") + bad)) ==
          ConfigError::kUnsupportedVersion);
  }
  CHECK(error_of(replace(kGood, "\"version\":1", "\"version\":\"1\"")) == ConfigError::kWrongType);
}

TEST(wrong_types_are_rejected) {
  CHECK(error_of("[]") == ConfigError::kWrongType);
  CHECK(error_of(replace(kGood, "\"test\"", "5")) == ConfigError::kWrongType);
  CHECK(error_of(replace(kGood, "\"standard\"", "null")) == ConfigError::kWrongType);
  CHECK(error_of(with_gain("\"0.5\"")) == ConfigError::kWrongType);
  CHECK(error_of(with_gain("true")) == ConfigError::kWrongType);
  CHECK(error_of(with_gain("{}")) == ConfigError::kWrongType);
  CHECK(error_of(with_gain("tru")) == ConfigError::kSyntax);
  CHECK(error_of(config_json("1")) == ConfigError::kWrongType);
  CHECK(error_of(replace(kGood, "\"drive\"", "3")) == ConfigError::kWrongType);
  CHECK(error_of(R"({"version":1,"name":"n","layout":"standard","effects":{}})") ==
        ConfigError::kWrongType);
}

TEST(unknown_repeated_and_missing_keys_are_rejected) {
  auto fault = fault_of(replace(kGood, "\"name\"", "\"nom\""));
  CHECK(fault.error == ConfigError::kUnknownKey);
  CHECK(fault.offset == 13 && fault.effect == ConfigFault::kNoEffect && fault.key.empty());
  CHECK(error_of(replace(kGood, "\"name\"", "\"Name\"")) == ConfigError::kUnknownKey);

  fault = fault_of(replace(kGood, "\"layout\"", "\"name\":\"x\",\"layout\""));
  CHECK(fault.error == ConfigError::kRepeatedKey && fault.key == "name");

  fault = fault_of(replace(kGood, "\"name\":\"test\",", ""));
  CHECK(fault.error == ConfigError::kMissingKey && fault.key == "name");

  const std::string two = config_json(std::string(kDelayJson) + "," + kDriveJson);
  CHECK(accepts(two));
  fault = fault_of(replace(two, "\"tone\":0.5", "\"tune\":0.5"));
  CHECK(fault.error == ConfigError::kUnknownKey && fault.effect == 1 && fault.key.empty());
  // A key that belongs to another Effect.
  fault = fault_of(replace(two, "\"tone\":0.5", "\"tone\":0.5,\"mix\":0"));
  CHECK(fault.error == ConfigError::kUnknownKey && fault.effect == 1 && fault.key == "mix");
  fault = fault_of(replace(two, "\"tone\":0.5", "\"tone\":0.5,\"tone\":0.5"));
  CHECK(fault.error == ConfigError::kRepeatedKey && fault.effect == 1 && fault.key == "tone");
  fault = fault_of(replace(two, "\"tone\":0.5,", ""));
  CHECK(fault.error == ConfigError::kMissingKey && fault.effect == 1 && fault.key == "tone");
  fault = fault_of(replace(two, "\"type\":\"drive\",", ""));
  CHECK(fault.error == ConfigError::kMissingKey && fault.effect == 1 && fault.key == "type");
  fault = fault_of(replace(two, "\"type\":\"drive\",", "\"type\":\"drive\",\"type\":\"drive\","));
  CHECK(fault.error == ConfigError::kRepeatedKey && fault.key == "type");

  // Every known key at once: more members than any one Effect has.
  CHECK(
      error_of(config_json(
          R"({"type":"eq","gain":0,"tone":0,"level_db":0,"limit_db":1,"low_hz":40,"low_db":0,"mid_hz":200,"mid_db":0,"high_hz":1500,"high_db":0,"time_ms":20,"feedback":0,"mix":0})")) ==
      ConfigError::kUnknownKey);
}

TEST(names_are_1_to_32_printable_ascii) {
  CHECK(accepts(config_json(kDriveJson, "x")));
  CHECK(accepts(config_json(kDriveJson, std::string(32, 'x'))));
  CHECK(accepts(config_json(kDriveJson, " ~")));
  CHECK(error_of(config_json(kDriveJson, "")) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, std::string(33, 'x'))) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, "\x7F")) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, "\xC3\xA9")) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, "a\\tb")) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, "a\\u0000b")) == ConfigError::kBadName);
  CHECK(error_of(config_json(kDriveJson, "\\u00e9")) == ConfigError::kBadName);
}

TEST(escapes_decode_in_keys_and_values) {
  Config c;
  CHECK(!parse_config(config_json(kDriveJson, R"(A\u0042\"\\\/)"), c));
  CHECK(std::strcmp(c.name, "AB\"\\/") == 0);
  // 32 characters written as 192 bytes of escapes.
  std::string escaped;
  for (int i = 0; i < 32; ++i) escaped += "\\u0041";
  CHECK(!parse_config(config_json(kDriveJson, escaped), c));
  CHECK(std::strcmp(c.name, std::string(32, 'A').c_str()) == 0);

  CHECK(accepts(replace(kGood, "\"name\"", "\"n\\u0061me\"")));
  CHECK(accepts(replace(kGood, "\"gain\"", "\"g\\u0061in\"")));
  CHECK(accepts(replace(kGood, "\"type\":\"drive\"", "\"t\\u0079pe\":\"dr\\u0069ve\"")));
  CHECK(accepts(replace(kGood, "\"standard\"", "\"st\\u0061ndard\"")));
  CHECK(error_of(replace(kGood, "\"gain\"", "\"gain\\u0000\"")) == ConfigError::kUnknownKey);
  CHECK(error_of(replace(kGood, "\"gain\"", "\"\\u0167ain\"")) == ConfigError::kUnknownKey);
}

TEST(layout_and_effect_names_are_exact) {
  CHECK(error_of(replace(kGood, "standard", "Standard")) == ConfigError::kUnknownLayout);
  CHECK(error_of(replace(kGood, "standard", "standard2")) == ConfigError::kUnknownLayout);
  const auto fault = fault_of(replace(kGood, "\"drive\"", "\"Drive\""));
  CHECK(fault.error == ConfigError::kUnknownEffect && fault.effect == 0 && fault.key == "type");
}

TEST(one_to_eight_effects) {
  std::string effects = kDriveJson;
  for (int i = 1; i < 8; ++i) effects += std::string(",") + kDriveJson;
  Config c;
  CHECK(!parse_config(config_json(effects), c));
  CHECK(c.effect_count == 8);
  CHECK(error_of(config_json(effects + "," + kDriveJson)) == ConfigError::kTooManyEffects);
  CHECK(error_of(config_json("")) == ConfigError::kNoEffects);
  CHECK(error_of(config_json(" ")) == ConfigError::kNoEffects);
}

TEST(every_range_end_is_accepted_and_just_beyond_is_not) {
  struct Range {
    const char* effect;
    const char* key;
    const char* value;  // The value in the base text.
    const char* low;
    const char* below;
    const char* high;
    const char* above;
  };
  const char* const eq =
      R"({"type":"eq","limit_db":24,"low_hz":100,"low_db":0,"mid_hz":800,"mid_db":0,"high_hz":5000,"high_db":0})";
  const Range ranges[] = {
      {kDriveJson, "gain", "0.5", "0", "-0.000001", "1", "1.000001"},
      {kDriveJson, "tone", "0.5", "0", "-1e-60", "1", "1.000001"},
      {kDriveJson, "level_db", "0", "-24", "-24.00001", "12", "12.00001"},
      {eq, "limit_db", "24", "1", "0.999999", "24", "24.00001"},
      {eq, "low_hz", "100", "40", "39.99999", "500", "500.0001"},
      {eq, "low_db", "0", "-24", "-24.00001", "24", "24.00001"},
      {eq, "mid_hz", "800", "200", "199.9999", "4000", "4000.001"},
      {eq, "mid_db", "0", "-24", "-24.00001", "24", "24.00001"},
      {eq, "high_hz", "5000", "1500", "1499.999", "10000", "10000.01"},
      {eq, "high_db", "0", "-24", "-24.00001", "24", "24.00001"},
      {kDelayJson, "time_ms", "350", "20", "19.99999", "2000", "2000.001"},
      {kDelayJson, "feedback", "0.3", "0", "-0.000001", "0.95", "0.950001"},
      {kDelayJson, "mix", "0.4", "0", "-0.000001", "1", "1.000001"},
  };
  for (const Range& r : ranges) {
    const std::string key = std::string("\"") + r.key + "\":";
    const auto with = [&](const char* v) {
      return config_json(replace(r.effect, key + r.value, key + v));
    };
    CHECK(accepts(with(r.low)));
    CHECK(accepts(with(r.high)));
    for (const char* bad : {r.below, r.above, "1e999999999999", "-1e999999999999"}) {
      const auto fault = fault_of(with(bad));
      CHECK(fault.error == ConfigError::kOutOfRange);
      CHECK(fault.effect == 0 && fault.key == r.key);
    }
  }
}

TEST(limit_db_narrows_the_bands) {
  const std::string base = config_json(kEqJson);  // limit_db 12
  for (const char* key : {"low_db\":-3", "mid_db\":4", "high_db\":2"}) {
    const std::string name = std::string(key).substr(0, std::string(key).find('"'));
    const auto with = [&](const std::string& v) {
      std::string member = "\"";
      member.append(name).append("\":").append(v);
      return replace(base, "\"" + std::string(key), member);
    };
    CHECK(accepts(with("12")));
    CHECK(accepts(with("-12")));
    for (const char* bad : {"12.00001", "-12.00001"}) {
      const auto fault = fault_of(with(bad));
      CHECK(fault.error == ConfigError::kOutOfRange && fault.key == name);
    }
  }
  // A bad limit is what gets reported, not the bands it would narrow.
  CHECK(fault_of(replace(base, "\"limit_db\":12", "\"limit_db\":0.5")).key == "limit_db");
}

TEST(number_grammar_is_strict) {
  for (const char* bad : {"+0.5", "00", "01", ".5", "0.", "0.e1", "1e", "1e+", "-", "--1", "0x1",
                          "NaN", "Infinity", "-Infinity", "0.5.5", "1 2"}) {
    CHECK(error_of(with_gain(bad)) == ConfigError::kSyntax);
  }
  for (const char* good :
       {"0", "-0", "0.5", "5e-1", "5E-1", "0.05e+1", "0e999999999999", "1e-999999999999"}) {
    CHECK(accepts(with_gain(good)));
  }
  CHECK(accepts(with_gain("0." + std::string(3000, '3'))));
  CHECK(accepts(with_gain("1" + std::string(3000, '0') + "e-3000")));
  CHECK(accepts(with_gain("0." + std::string(3000, '0') + "1e3000")));
}

TEST(numbers_are_within_one_ulp) {
  std::uint32_t state = 1;
  const auto next = [&](std::uint32_t bound) {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return state % bound;
  };
  const auto ulps = [](float a, float b) {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::memcpy(&x, &a, sizeof x);
    std::memcpy(&y, &b, sizeof y);
    return std::abs(x - y);
  };
  int worst = 0;
  for (int i = 0; i < 20000; ++i) {
    // 0.ddd...  with up to 40 digits and up to 45 leading zeros, all inside gain's range.
    std::string number = "0." + std::string(next(4) != 0 ? next(3) : next(45), '0');
    for (std::uint32_t d = next(40) + 1; d > 0; --d) number += static_cast<char>('0' + next(10));
    Config c;
    CHECK(!parse_config(with_gain(number), c));
    const int u =
        ulps(c.effects[0].values[omni::drive::kGain], std::strtof(number.c_str(), nullptr));
    worst = std::max(worst, u);
  }
  CHECK(worst <= 1);
}

TEST(a_rejected_config_leaves_the_output_alone) {
  Config out;
  std::memset(&out, 0x5A, sizeof out);
  Config before;
  std::memcpy(&before, &out, sizeof out);
  CHECK(parse_config(replace(kGood, "]}", "]} x"), out));
  // Every byte has to be as it was, padding included.
  // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison,cert-exp42-c,cert-flp37-c)
  CHECK(std::memcmp(&out, &before, sizeof out) == 0);
}
