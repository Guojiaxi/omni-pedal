#pragma once

#include <cstddef>

namespace omni {

inline constexpr float kSampleRate = 48000.0F;
inline constexpr std::size_t kMaxBlockFrames = 48;
inline constexpr std::size_t kCrossfadeFrames = 960;  // 20 ms

struct DelayMemory {
  float* data;
  std::size_t frames;
};

}  // namespace omni
