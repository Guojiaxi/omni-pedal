#include <cmath>

#include "pc/wav.hpp"

namespace omni::pc {

std::vector<float> resample(const std::vector<float>& in, std::uint32_t from, std::uint32_t to) {
  if (from == to) return in;
  constexpr double kPi = 3.14159265358979323846;
  constexpr int kHalfWidth = 32;  // Input samples on each side.
  const double step = static_cast<double>(from) / static_cast<double>(to);
  // Cut a little below the lower of the two Nyquist frequencies.
  const double cutoff = 0.95 * (step > 1.0 ? 1.0 / step : 1.0);

  std::vector<float> out(static_cast<std::size_t>(static_cast<double>(in.size()) / step));
  for (std::size_t n = 0; n < out.size(); ++n) {
    const double time = static_cast<double>(n) * step;
    const long centre = static_cast<long>(time);
    double sum = 0.0;
    double weight = 0.0;
    for (long k = centre - kHalfWidth + 1; k <= centre + kHalfWidth; ++k) {
      const double x = time - static_cast<double>(k);
      const double angle = kPi * cutoff * x;
      const double sinc = x == 0.0 ? 1.0 : std::sin(angle) / angle;
      const double phase = kPi * x / kHalfWidth;
      const double window = 0.42 + 0.5 * std::cos(phase) + 0.08 * std::cos(2.0 * phase);
      const double tap = sinc * window;
      weight += tap;
      if (k >= 0 && k < static_cast<long>(in.size())) {
        sum += tap * static_cast<double>(in[static_cast<std::size_t>(k)]);
      }
    }
    out[n] = static_cast<float>(sum / weight);
  }
  return out;
}

}  // namespace omni::pc
