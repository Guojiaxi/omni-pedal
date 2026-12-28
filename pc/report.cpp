#include "pc/report.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace omni::pc {

bool read_file(const std::string& path, std::size_t limit, std::string& out) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  out.clear();
  char buffer[OMNI_PC_READ_CHUNK_BYTES];
  while (out.size() < limit && file) {
    file.read(buffer, static_cast<std::streamsize>(std::min(sizeof buffer, limit - out.size())));
    out.append(buffer, static_cast<std::size_t>(file.gcount()));
  }
  return !file.bad();
}

void print_rejection(const std::string& path, std::string_view text, const Rejection& rejection) {
  std::fprintf(stderr, "%s:", path.c_str());
  // Only a fault found by the parser has a place in the text.
  if (rejection.reason < Rejection::kLoadBase) {
    std::size_t line = 1;
    std::size_t column = 1;
    for (std::size_t i = 0; i < rejection.offset && i < text.size(); ++i) {
      if (text[i] == '\n') {
        ++line;
        column = 1;
      } else {
        ++column;
      }
    }
    std::fprintf(stderr, "%zu:%zu:", line, column);
  }
  const std::string_view message = omni::describe(rejection);
  std::fprintf(stderr, " %.*s", static_cast<int>(message.size()), message.data());
  if (rejection.effect != ConfigFault::kNoEffect) {
    std::fprintf(stderr, " (Effect %d)", rejection.effect + 1);
  }
  if (!rejection.key.empty()) {
    std::fprintf(stderr, " (key \"%.*s\")", static_cast<int>(rejection.key.size()),
                 rejection.key.data());
  }
  std::fprintf(stderr, "\n");
}

void print_config(const Config& config) {
  // Standard is the only Layout there is.
  std::printf("\"%s\", Standard Layout\n", config.name);
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    const EffectConfig& effect = config.effects[i];
    const EffectSpec& names = spec(effect.type);
    std::printf("  %zu. %-5.*s", i + 1, static_cast<int>(names.type.size()), names.type.data());
    for (std::size_t p = 0; p < names.param_count; ++p) {
      // Seven digits are as many as a Config's numbers keep.
      std::printf("  %.*s %.7g", static_cast<int>(names.params[p].key.size()),
                  names.params[p].key.data(), static_cast<double>(effect.values[p]));
    }
    std::printf("\n");
  }
}

std::string_view describe(NoConfig why) {
  switch (why) {
    case NoConfig::kActive: return "one is active";
    case NoConfig::kNeverSaved: return "none was ever saved";
    case NoConfig::kUnreadable: return "the saved one is unreadable";
    case NoConfig::kRejected: return "the saved one was rejected";
    case NoConfig::kSkipped: return "the saved one was skipped after repeated resets";
  }
  return "unknown reason";
}

}  // namespace omni::pc
