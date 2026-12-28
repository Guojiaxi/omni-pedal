#include "omni/config.hpp"

#include <algorithm>

namespace omni {
namespace {

static_assert(sizeof(Config) <= OMNI_CONFIG_SIZE_CEILING,
              "Config must stay small enough to copy on the stack");

static_assert(OMNI_CONFIG_VERSION == 1, "Number::is_one is how the parser checks the version");

constexpr std::string_view kTopKeys[] = {"version", "name", "layout", "effects"};
enum TopKey : std::uint8_t { kVersion, kName, kLayout, kEffects, kTopKeyCount };
constexpr std::string_view kTypeKey = "type";

// A decoded JSON string. Nothing the schema accepts is longer than a name or
// holds a byte above OMNI_ASCII_LAST, so anything else is only marked as unmatchable.
struct Text {
  char data[OMNI_CONFIG_MAX_NAME_LENGTH] = {};
  std::uint8_t size = 0;
  bool unmatchable = false;

  void push(std::uint32_t code) {
    if (code > OMNI_ASCII_LAST || size == OMNI_CONFIG_MAX_NAME_LENGTH) {
      unmatchable = true;
    } else {
      data[size++] = static_cast<char>(code);
    }
  }
  [[nodiscard]] bool is(std::string_view other) const {
    return !unmatchable && std::string_view(data, size) == other;
  }
};

struct Number {
  float value = 0.0F;
  bool negative = false;  // Below zero, even if `value` rounded to zero.
  bool is_one = false;    // Exactly 1, judged on the decimal digits.
};

// The digits of a number as written: mantissa * 10^exponent.
struct Decimal {
  std::uint64_t mantissa = 0;
  int digits = 0;  // In the mantissa.
  int exponent = 0;
  bool dropped = false;  // Nonzero digits did not fit in the mantissa.

  void push(char c, bool fraction) {
    const auto digit = static_cast<std::uint64_t>(c - '0');
    if (digits == OMNI_NUMBER_KEPT_DIGITS) {
      dropped = dropped || digit != 0;
      if (!fraction) ++exponent;
      return;
    }
    mantissa = mantissa * 10 + digit;
    if (mantissa != 0) ++digits;
    if (fraction) --exponent;
  }

  [[nodiscard]] bool is_one() const {
    std::uint64_t rest = mantissa;
    int power = exponent;
    while (rest != 0 && rest % 10 == 0) {
      rest /= 10;
      ++power;
    }
    return !dropped && rest == 1 && power == 0;
  }
};

bool is_digit(char c) { return c >= '0' && c <= '9'; }

int hex_value(char c) {
  if (is_digit(c)) return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Each power of ten used is exact in a double, so the few roundings here are
// far smaller than one float ulp.
float to_float(const Decimal& decimal) {
  const int magnitude = decimal.exponent + decimal.digits;
  if (decimal.mantissa == 0 || magnitude < OMNI_NUMBER_MIN_MAGNITUDE) return 0.0F;
  if (magnitude > OMNI_NUMBER_MAX_MAGNITUDE) return OMNI_NUMBER_HUGE;
  auto value = static_cast<double>(decimal.mantissa);
  int exponent = decimal.exponent;
  while (exponent != 0) {
    const int step = std::clamp(exponent, -OMNI_NUMBER_EXACT_POWER, OMNI_NUMBER_EXACT_POWER);
    double power = 1.0;
    for (int i = 0; i < (step < 0 ? -step : step); ++i) power *= 10.0;
    value = step < 0 ? value / power : value * power;
    exponent -= step;
  }
  return static_cast<float>(value);
}

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  ConfigFault parse(Config& out) {
    if (text_.size() > OMNI_CONFIG_MAX_BYTES) {
      fail(ConfigError::kTooLarge, 0);
    } else if (config()) {
      out = config_;
    }
    return fault_;
  }

 private:
  bool fail(ConfigError error, std::size_t offset) {
    fault_.error = error;
    fault_.offset = static_cast<std::uint16_t>(offset);
    fault_.effect = effect_;
    fault_.key = key_;
    return false;
  }
  bool syntax() { return fail(ConfigError::kSyntax, pos_); }

  [[nodiscard]] bool at(char c) const { return pos_ < text_.size() && text_[pos_] == c; }
  [[nodiscard]] bool at_digit() const { return pos_ < text_.size() && is_digit(text_[pos_]); }
  void skip_space() {
    while (at(' ') || at('\t') || at('\n') || at('\r')) ++pos_;
  }
  bool consume(char c) {
    skip_space();
    if (!at(c)) return false;
    ++pos_;
    return true;
  }
  bool expect(char c) { return consume(c) || syntax(); }

  // Called when the next value is not of the wanted type.
  bool wrong_type() {
    if (at('"') || at('{') || at('[') || at('-') || at_digit()) {
      return fail(ConfigError::kWrongType, pos_);
    }
    for (const std::string_view literal : {"true", "false", "null"}) {
      if (text_.substr(pos_, literal.size()) == literal) {
        return fail(ConfigError::kWrongType, pos_);
      }
    }
    return syntax();
  }

  bool string(Text& out) {
    skip_space();
    if (!at('"')) return wrong_type();
    ++pos_;
    while (pos_ < text_.size()) {
      const auto c = static_cast<unsigned char>(text_[pos_]);
      if (c == '"') {
        ++pos_;
        return true;
      }
      if (c < OMNI_ASCII_FIRST_PRINTABLE) return syntax();
      ++pos_;
      if (c != '\\') {
        out.push(c);
      } else if (!escape(out)) {
        return false;
      }
    }
    return syntax();
  }

  bool escape(Text& out) {
    if (pos_ >= text_.size()) return syntax();
    const char c = text_[pos_++];
    switch (c) {
      case '"':
      case '\\':
      case '/': out.push(static_cast<unsigned char>(c)); return true;
      case 'b': out.push('\b'); return true;
      case 'f': out.push('\f'); return true;
      case 'n': out.push('\n'); return true;
      case 'r': out.push('\r'); return true;
      case 't': out.push('\t'); return true;
      case 'u': break;
      default: return fail(ConfigError::kSyntax, pos_ - 1);
    }
    std::uint32_t code = 0;
    for (int i = 0; i < OMNI_JSON_UNICODE_DIGITS; ++i) {
      const int digit = pos_ < text_.size() ? hex_value(text_[pos_]) : -1;
      if (digit < 0) return syntax();
      code = code * 16 + static_cast<std::uint32_t>(digit);
      ++pos_;
    }
    out.push(code);
    return true;
  }

  bool number(Number& out) {
    skip_space();
    if (!at('-') && !at_digit()) return wrong_type();
    const bool minus = at('-');
    if (minus) ++pos_;
    if (!at_digit()) return syntax();

    Decimal decimal;
    if (at('0')) {
      ++pos_;
    } else {
      while (at_digit()) decimal.push(text_[pos_++], false);
    }
    if (at('.')) {
      ++pos_;
      if (!at_digit()) return syntax();
      while (at_digit()) decimal.push(text_[pos_++], true);
    }
    if ((at('e') || at('E')) && !exponent(decimal)) return false;

    const float magnitude = to_float(decimal);
    out.value = minus ? -magnitude : magnitude;
    out.negative = minus && decimal.mantissa != 0;
    out.is_one = !minus && decimal.is_one();
    return true;
  }

  bool exponent(Decimal& decimal) {
    ++pos_;
    const bool down = at('-');
    if (at('-') || at('+')) ++pos_;
    if (!at_digit()) return syntax();
    int power = 0;
    while (at_digit()) {
      if (power < OMNI_NUMBER_EXPONENT_STOP) power = power * 10 + (text_[pos_] - '0');
      ++pos_;
    }
    decimal.exponent += down ? -power : power;
    return true;
  }

  // Walks one object. `member` is called with each decoded key, positioned at
  // its value. On success `closing` is the offset of the closing brace.
  template <typename Member>
  bool object(Member member, std::size_t& closing) {
    skip_space();
    if (!at('{')) return wrong_type();
    ++pos_;
    if (!consume('}')) {
      do {
        skip_space();
        const std::size_t key_offset = pos_;
        if (!at('"')) return syntax();
        Text key;
        if (!string(key) || !expect(':')) return false;
        skip_space();
        if (!member(key, key_offset)) return false;
        key_ = {};
      } while (consume(','));
      if (!expect('}')) return false;
    }
    closing = pos_ - 1;
    return true;
  }

  bool config() {
    unsigned seen = 0;
    std::size_t closing = 0;
    const auto member = [&](const Text& key, std::size_t key_offset) {
      unsigned id = 0;
      while (id < kTopKeyCount && !key.is(kTopKeys[id])) ++id;
      if (id == kTopKeyCount) return fail(ConfigError::kUnknownKey, key_offset);
      key_ = kTopKeys[id];
      if ((seen & (1U << id)) != 0) return fail(ConfigError::kRepeatedKey, key_offset);
      seen |= 1U << id;
      const std::size_t value_offset = pos_;
      switch (static_cast<TopKey>(id)) {
        case kVersion: {
          Number n{};
          if (!number(n)) return false;
          return n.is_one || fail(ConfigError::kUnsupportedVersion, value_offset);
        }
        case kName: return name();
        case kLayout: {
          Text layout;
          if (!string(layout)) return false;
          config_.layout = LayoutId::kStandard;
          return layout.is("standard") || fail(ConfigError::kUnknownLayout, value_offset);
        }
        case kEffects: return effects();
        case kTopKeyCount: break;
      }
      return false;
    };
    if (!object(member, closing)) return false;
    for (unsigned id = 0; id < kTopKeyCount; ++id) {
      if ((seen & (1U << id)) == 0) {
        key_ = kTopKeys[id];
        return fail(ConfigError::kMissingKey, closing);
      }
    }
    skip_space();
    return pos_ == text_.size() || fail(ConfigError::kTrailingData, pos_);
  }

  bool name() {
    const std::size_t offset = pos_;
    Text text;
    if (!string(text)) return false;
    bool printable = !text.unmatchable && text.size > 0;
    for (std::size_t i = 0; i < text.size; ++i) {
      printable = printable && text.data[i] >= OMNI_ASCII_FIRST_PRINTABLE &&
                  text.data[i] <= OMNI_ASCII_LAST_PRINTABLE;
      config_.name[i] = text.data[i];
    }
    config_.name[text.size] = '\0';
    return printable || fail(ConfigError::kBadName, offset);
  }

  bool effects() {
    if (!at('[')) return wrong_type();
    ++pos_;
    if (consume(']')) return fail(ConfigError::kNoEffects, pos_ - 1);
    do {
      skip_space();
      if (config_.effect_count == OMNI_CONFIG_MAX_EFFECTS) {
        return fail(ConfigError::kTooManyEffects, pos_);
      }
      effect_ = static_cast<std::int8_t>(config_.effect_count);
      const std::string_view outer = key_;
      key_ = {};
      if (!effect(config_.effects[config_.effect_count])) return false;
      key_ = outer;
      effect_ = ConfigFault::kNoEffect;
      ++config_.effect_count;
    } while (consume(','));
    return expect(']');
  }

  // "type" may come after the parameters, so members are collected under any
  // Effect's key names and matched against the type at the closing brace.
  struct Member {
    std::string_view key;
    Number number;
    std::uint16_t key_offset = 0;
    std::uint16_t value_offset = 0;
  };
  struct Members {
    // Repeated keys are refused, so there are never more than the distinct ones.
    Member list[kEffectTypeCount * OMNI_EFFECT_MAX_PARAMS];
    std::size_t count = 0;
    bool has_type = false;

    [[nodiscard]] const Member* find(std::string_view key) const {
      for (std::size_t i = 0; i < count; ++i) {
        if (list[i].key == key) return &list[i];
      }
      return nullptr;
    }
  };

  static std::string_view known_param(const Text& key) {
    for (std::size_t t = 0; t < kEffectTypeCount; ++t) {
      const EffectSpec& s = spec(static_cast<EffectType>(t));
      for (std::size_t i = 0; i < s.param_count; ++i) {
        if (key.is(s.params[i].key)) return s.params[i].key;
      }
    }
    return {};
  }

  static bool has_param(const EffectSpec& s, std::string_view key) {
    for (std::size_t p = 0; p < s.param_count; ++p) {
      if (s.params[p].key == key) return true;
    }
    return false;
  }

  bool effect(EffectConfig& out) {
    Members members;
    std::size_t closing = 0;
    const auto member = [&](const Text& key, std::size_t key_offset) {
      return key.is(kTypeKey) ? effect_type(members, out.type, key_offset)
                              : effect_param(members, key, key_offset);
    };
    if (!object(member, closing)) return false;
    if (!members.has_type) {
      key_ = kTypeKey;
      return fail(ConfigError::kMissingKey, closing);
    }
    const EffectSpec& s = spec(out.type);
    return match_keys(s, members, closing, out) && check_ranges(s, members, out);
  }

  bool effect_type(Members& members, EffectType& out, std::size_t key_offset) {
    key_ = kTypeKey;
    if (members.has_type) return fail(ConfigError::kRepeatedKey, key_offset);
    members.has_type = true;
    const std::size_t value_offset = pos_;
    Text type;
    if (!string(type)) return false;
    for (std::size_t t = 0; t < kEffectTypeCount; ++t) {
      if (type.is(spec(static_cast<EffectType>(t)).type)) {
        out = static_cast<EffectType>(t);
        return true;
      }
    }
    return fail(ConfigError::kUnknownEffect, value_offset);
  }

  bool effect_param(Members& members, const Text& key, std::size_t key_offset) {
    const std::string_view known = known_param(key);
    if (known.empty()) return fail(ConfigError::kUnknownKey, key_offset);
    key_ = known;
    if (members.find(known)) return fail(ConfigError::kRepeatedKey, key_offset);
    Member& m = members.list[members.count];
    m.key = known;
    m.key_offset = static_cast<std::uint16_t>(key_offset);
    m.value_offset = static_cast<std::uint16_t>(pos_);
    if (!number(m.number)) return false;
    ++members.count;
    return true;
  }

  // Every member belongs to the Effect, and every parameter has a member.
  bool match_keys(const EffectSpec& s, const Members& members, std::size_t closing,
                  EffectConfig& out) {
    for (std::size_t i = 0; i < members.count; ++i) {
      if (!has_param(s, members.list[i].key)) {
        key_ = members.list[i].key;
        return fail(ConfigError::kUnknownKey, members.list[i].key_offset);
      }
    }
    for (std::size_t p = 0; p < s.param_count; ++p) {
      const Member* m = members.find(s.params[p].key);
      if (!m) {
        key_ = s.params[p].key;
        return fail(ConfigError::kMissingKey, closing);
      }
      out.values[p] = m->number.value;
    }
    return true;
  }

  bool check_ranges(const EffectSpec& s, const Members& members, const EffectConfig& effect) {
    // Fixed ranges first, so that a narrowing value is known to be good.
    for (const bool narrowed : {false, true}) {
      for (std::size_t p = 0; p < s.param_count; ++p) {
        const ParamSpec& param = s.params[p];
        if ((param.limited_by != ParamSpec::kFixedRange) != narrowed) continue;
        const float max = narrowed ? effect.values[param.limited_by] : param.max;
        const float min = narrowed ? -max : param.min;
        const Member& m = *members.find(param.key);
        const float value = m.number.value;
        if (value < min || value > max || (min >= 0.0F && m.number.negative)) {
          key_ = param.key;
          return fail(ConfigError::kOutOfRange, m.value_offset);
        }
      }
    }
    return true;
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  std::int8_t effect_ = ConfigFault::kNoEffect;
  std::string_view key_;
  ConfigFault fault_ = {};
  Config config_ = {};
};

}  // namespace

ConfigFault parse_config(std::string_view text, Config& out) { return Parser(text).parse(out); }

}  // namespace omni
