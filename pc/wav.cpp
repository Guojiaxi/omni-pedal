#include <cmath>
#include <cstring>

#include "pc/wav.hpp"

namespace omni::pc {
namespace {

constexpr std::uint16_t kPcm = 1;
constexpr std::uint16_t kFloat = 3;
constexpr std::uint16_t kExtensible = 0xFFFE;

std::uint16_t read16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
std::uint32_t read32(const std::uint8_t* p) {
  return read16(p) | (static_cast<std::uint32_t>(read16(p + 2)) << 16);
}
bool tag(const std::uint8_t* p, const char* name) { return std::memcmp(p, name, 4) == 0; }

float sample_at(const std::uint8_t* p, std::uint16_t format, std::uint16_t bits) {
  if (format == kFloat) {
    const std::uint32_t raw = read32(p);
    float value;
    std::memcpy(&value, &raw, sizeof value);
    return value;
  }
  if (bits == 16) {
    return static_cast<float>(static_cast<std::int16_t>(read16(p))) / 32768.0F;
  }
  std::int32_t value = p[0] | (p[1] << 8) | (p[2] << 16);
  if (value & 0x800000) value -= 0x1000000;
  return static_cast<float>(value) / 8388608.0F;
}

}  // namespace

std::string decode_wav(const std::uint8_t* data, std::size_t size, Audio& out) {
  if (size < 12 || !tag(data, "RIFF") || !tag(data + 8, "WAVE")) return "not a WAV file";

  const std::uint8_t* format_chunk = nullptr;
  std::size_t format_size = 0;
  const std::uint8_t* samples = nullptr;
  std::size_t samples_size = 0;
  std::size_t at = 12;
  while (size - at >= 8) {
    const std::size_t length = read32(data + at + 4);
    if (length > size - at - 8) return "a chunk runs past the end of the file";
    if (tag(data + at, "fmt ")) {
      format_chunk = data + at + 8;
      format_size = length;
    } else if (tag(data + at, "data")) {
      samples = data + at + 8;
      samples_size = length;
    }
    const std::size_t step = 8 + length + (length & 1U);  // Chunks are word aligned.
    if (step > size - at) break;
    at += step;
  }
  if (!format_chunk || format_size < 16) return "no format chunk";
  if (!samples) return "no data chunk";

  std::uint16_t format = read16(format_chunk);
  const std::uint16_t channels = read16(format_chunk + 2);
  const std::uint32_t rate = read32(format_chunk + 4);
  const std::uint16_t block = read16(format_chunk + 12);
  const std::uint16_t bits = read16(format_chunk + 14);
  if (format == kExtensible) {
    if (format_size < 40) return "the format chunk is too short";
    format = read16(format_chunk + 24);
  }
  if (!((format == kPcm && (bits == 16 || bits == 24)) || (format == kFloat && bits == 32))) {
    return "only PCM 16 or 24 bit and 32-bit float are supported";
  }
  if (channels != 1 && channels != 2) return "only mono and stereo are supported";
  if (rate != 44100 && rate != 48000) return "only 44.1 and 48 kHz are supported";
  const std::size_t width = bits / 8U;
  if (block != width * channels) return "the block size does not match the format";
  if (samples_size % block != 0) return "the data ends partway through a sample";

  out.rate = rate;
  out.samples.clear();
  out.samples.reserve(samples_size / block);
  for (std::size_t frame = 0; frame < samples_size; frame += block) {
    float sum = 0.0F;
    for (std::size_t c = 0; c < channels; ++c) {
      sum += sample_at(samples + frame + c * width, format, bits);
    }
    if (!std::isfinite(sum)) return "a sample is not a finite number";
    out.samples.push_back(sum / static_cast<float>(channels));
  }
  return "";
}

std::vector<std::uint8_t> encode_wav24(const Audio& audio) {
  std::vector<std::uint8_t> out;
  const auto text = [&](const char* s) { out.insert(out.end(), s, s + 4); };
  const auto put = [&](std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  };
  const std::uint32_t data_size = static_cast<std::uint32_t>(audio.samples.size() * 3);
  text("RIFF");
  put(36 + data_size + (data_size & 1U), 4);
  text("WAVE");
  text("fmt ");
  put(16, 4);
  put(kPcm, 2);
  put(1, 2);
  put(audio.rate, 4);
  put(audio.rate * 3, 4);
  put(3, 2);
  put(24, 2);
  text("data");
  put(data_size, 4);
  for (float sample : audio.samples) {
    long value = std::lround(static_cast<double>(sample) * 8388608.0);
    if (value > 8388607) value = 8388607;
    if (value < -8388608) value = -8388608;
    put(static_cast<std::uint32_t>(value), 3);
  }
  if (data_size & 1U) out.push_back(0);
  return out;
}

}  // namespace omni::pc
