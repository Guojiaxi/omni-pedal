#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "pc/wav.hpp"
#include "signal.hpp"

using omni::pc::Audio;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& out, std::uint32_t value, unsigned bytes) {
  for (unsigned i = 0; i < bytes; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
}

Bytes wav(std::uint16_t format, std::uint16_t channels, std::uint32_t rate, std::uint16_t bits,
          const Bytes& data) {
  Bytes out{'R', 'I', 'F', 'F'};
  put(out, static_cast<std::uint32_t>(36 + data.size()), 4);
  for (char c : std::string("WAVEfmt ")) out.push_back(static_cast<std::uint8_t>(c));
  put(out, 16, 4);
  put(out, format, 2);
  put(out, channels, 2);
  put(out, rate, 4);
  put(out, rate * channels * bits / 8, 4);
  put(out, static_cast<std::uint32_t>(channels * bits / 8), 2);
  put(out, bits, 2);
  for (char c : std::string("data")) out.push_back(static_cast<std::uint8_t>(c));
  put(out, static_cast<std::uint32_t>(data.size()), 4);
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

// From an exactly sized copy, so that AddressSanitizer sees any overread.
std::string decode(const Bytes& bytes, Audio& out) {
  const std::unique_ptr<std::uint8_t[]> exact(new std::uint8_t[bytes.size()]);
  if (!bytes.empty()) std::memcpy(exact.get(), bytes.data(), bytes.size());
  return std::string(omni::pc::decode_wav(exact.get(), bytes.size(), out));
}

}  // namespace

TEST(wav_reads_16_24_and_float_and_averages_stereo) {
  Audio a;
  Bytes data;
  put(data, 0x4000, 2);  // 0.5
  put(data, 0x0000, 2);  // 0
  put(data, 0x8000, 2);  // -1
  put(data, 0x8000, 2);
  CHECK(decode(wav(1, 2, 44100, 16, data), a).empty());
  CHECK(a.rate == 44100 && a.samples == (std::vector<float>{0.25F, -1.0F}));
  CHECK(decode(wav(1, 1, 48000, 24, {0x00, 0x00, 0xC0}), a).empty());
  CHECK(a.samples == std::vector<float>{-0.5F});
  Bytes floats;
  put(floats, 0x3E800000, 4);  // 0.25
  CHECK(decode(wav(3, 1, 48000, 32, floats), a).empty());
  CHECK(a.samples == std::vector<float>{0.25F});
}

TEST(wav_written_by_the_tool_reads_back) {
  const Audio a{48000, {0.0F, 0.5F, -0.25F, 2.0F, -2.0F}};
  Audio b;
  CHECK(decode(omni::pc::encode_wav24(a), b).empty());
  CHECK(b.rate == 48000);
  CHECK(b.samples == (std::vector<float>{0.0F, 0.5F, -0.25F, 8388607.0F / 8388608.0F, -1.0F}));
}

TEST(wav_malformed_files_are_errors) {
  Audio a;
  const Bytes good = wav(1, 1, 48000, 16, {1, 2, 3, 4});
  CHECK(decode(good, a).empty());
  for (std::size_t length = 0; length < good.size(); ++length) {
    CHECK(!decode(Bytes(good.begin(), good.begin() + static_cast<long>(length)), a).empty());
  }
  CHECK(!decode(wav(1, 0, 48000, 16, {1, 2}), a).empty());
  CHECK(!decode(wav(1, 3, 48000, 16, {1, 2, 3, 4, 5, 6}), a).empty());
  CHECK(!decode(wav(1, 1, 96000, 16, {1, 2}), a).empty());
  CHECK(!decode(wav(1, 1, 48000, 8, {1, 2}), a).empty());
  CHECK(!decode(wav(1, 1, 48000, 24, {1, 2}), a).empty());
  CHECK(!decode(wav(3, 1, 48000, 32, {0, 0, 0xC0, 0x7F}), a).empty());  // NaN
  CHECK(!decode(wav(0xFFFE, 1, 48000, 16, {1, 2}), a).empty());
  // Every single damaged byte either decodes or fails, without reading outside.
  for (std::size_t i = 0; i < good.size(); ++i) {
    for (std::uint8_t value : {0x00, 0x01, 0x7F, 0xFF}) {
      Bytes bad = good;
      bad[i] = value;
      decode(bad, a);
    }
  }
}

TEST(wav_resampling_keeps_pitch_and_level) {
  std::vector<float> in(44100);
  for (std::size_t n = 0; n < in.size(); ++n) {
    in[n] =
        static_cast<float>(0.5 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(n) / 44100.0));
  }
  const auto out = omni::pc::resample(in, 44100, 48000);
  CHECK(out.size() == 48000);
  CHECK(std::fabs(amplitude_at(out, 1000.0, 4800, 4800) - 0.5) < 0.005);
}
