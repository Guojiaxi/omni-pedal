#pragma once

#include <cstddef>

namespace omni {

struct DelayMemory {
  float* data;
  std::size_t frames;
};

}  // namespace omni
