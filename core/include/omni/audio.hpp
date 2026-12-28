#pragma once

#include <cstddef>

#include "omni/defines.h"

namespace omni {

static_assert(OMNI_FRAMES_PER_MS * OMNI_MS_PER_SECOND == OMNI_SAMPLE_RATE_HZ,
              "every duration is counted in whole frames per millisecond");

struct DelayMemory {
  float* data;
  std::size_t frames;
};

}  // namespace omni
