#include <cmath>

#include "omni/defines.h"
#include "pc/wav.hpp"

namespace omni::pc {

std::vector<float> resample(const std::vector<float>& in, std::uint32_t from, std::uint32_t to) {
  if (from == to) return in;
  constexpr double kPi = OMNI_TWO_PI / 2.0;
  const double step = static_cast<double>(from) / static_cast<double>(to);
  const double cutoff = OMNI_PC_RESAMPLE_CUTOFF * (step > 1.0 ? 1.0 / step : 1.0);

  std::vector<float> out(static_cast<std::size_t>(static_cast<double>(in.size()) / step));
  for (std::size_t n = 0; n < out.size(); ++n) {
    const double time = static_cast<double>(n) * step;
    const auto centre = static_cast<std::int64_t>(time);
    double sum = 0.0;
    double weight = 0.0;
    for (std::int64_t k = centre - OMNI_PC_RESAMPLE_HALF_WIDTH + 1;
         k <= centre + OMNI_PC_RESAMPLE_HALF_WIDTH; ++k) {
      const double x = time - static_cast<double>(k);
      const double angle = kPi * cutoff * x;
      const double sinc = x == 0.0 ? 1.0 : std::sin(angle) / angle;
      const double phase = kPi * x / OMNI_PC_RESAMPLE_HALF_WIDTH;
      const double window = OMNI_PC_BLACKMAN_A0 + OMNI_PC_BLACKMAN_A1 * std::cos(phase) +
                            OMNI_PC_BLACKMAN_A2 * std::cos(2.0 * phase);
      const double tap = sinc * window;
      weight += tap;
      if (k >= 0 && k < static_cast<std::int64_t>(in.size())) {
        sum += tap * static_cast<double>(in[static_cast<std::size_t>(k)]);
      }
    }
    out[n] = static_cast<float>(sum / weight);
  }
  return out;
}

}  // namespace omni::pc
