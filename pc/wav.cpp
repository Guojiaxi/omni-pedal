#include "pc/wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "omni/defines.h"

namespace omni::pc {
namespace {

std::uint16_t read16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8U));
}
std::uint32_t read32(const std::uint8_t* p) {
  return read16(p) | (static_cast<std::uint32_t>(read16(p + 2)) << 16U);
}
bool tag(const std::uint8_t* p, const char* name) { return std::memcmp(p, name, 4) == 0; }

float sample_at(const std::uint8_t* p, std::uint16_t format, std::uint16_t bits) {
  if (format == OMNI_WAV_FORMAT_FLOAT) {
    const std::uint32_t raw = read32(p);
    float value = 0.0F;
    std::memcpy(&value, &raw, sizeof value);
    return value;
  }
  if (bits == OMNI_WAV_BITS_PCM_LOW) {
    return static_cast<float>(static_cast<std::int16_t>(read16(p))) /
           static_cast<float>(OMNI_WAV_FULL_SCALE_16);
  }
  auto value = static_cast<std::int32_t>(read16(p) | (static_cast<std::uint32_t>(p[2]) << 16U));
  if (value >= OMNI_WAV_FULL_SCALE_24) value -= 2 * OMNI_WAV_FULL_SCALE_24;
  return static_cast<float>(value) / static_cast<float>(OMNI_WAV_FULL_SCALE_24);
}

struct Chunk {
  const std::uint8_t* data = nullptr;
  std::size_t size = 0;
};

// Finds the format and sample chunks. Returns what is wrong, or null.
const char* find_chunks(const std::uint8_t* data, std::size_t size, Chunk& format, Chunk& samples) {
  if (size < OMNI_WAV_RIFF_HEADER_BYTES || !tag(data, "RIFF") ||
      !tag(data + OMNI_WAV_CHUNK_HEADER_BYTES, "WAVE")) {
    return "not a WAV file";
  }
  std::size_t at = OMNI_WAV_RIFF_HEADER_BYTES;
  while (size - at >= OMNI_WAV_CHUNK_HEADER_BYTES) {
    const std::size_t length = read32(data + at + 4);
    if (length > size - at - OMNI_WAV_CHUNK_HEADER_BYTES) {
      return "a chunk runs past the end of the file";
    }
    const Chunk chunk = {data + at + OMNI_WAV_CHUNK_HEADER_BYTES, length};
    if (tag(data + at, "fmt ")) format = chunk;
    if (tag(data + at, "data")) samples = chunk;
    // Chunks are word aligned.
    const std::size_t step = OMNI_WAV_CHUNK_HEADER_BYTES + length + (length & 1U);
    if (step > size - at) break;
    at += step;
  }
  if (!format.data || format.size < OMNI_WAV_FMT_BYTES) return "no format chunk";
  if (!samples.data) return "no data chunk";
  return nullptr;
}

bool is_supported(std::uint16_t format, std::uint16_t bits) {
  if (format == OMNI_WAV_FORMAT_FLOAT) return bits == OMNI_WAV_BITS_FLOAT;
  return format == OMNI_WAV_FORMAT_PCM &&
         (bits == OMNI_WAV_BITS_PCM_LOW || bits == OMNI_WAV_BITS_PCM_HIGH);
}

}  // namespace

std::string_view decode_wav(const std::uint8_t* data, std::size_t size, Audio& out) {
  Chunk header;
  Chunk samples;
  if (const char* problem = find_chunks(data, size, header, samples)) return problem;

  std::uint16_t format = read16(header.data);
  const std::uint16_t channels = read16(header.data + OMNI_WAV_FMT_CHANNELS_AT);
  const std::uint32_t rate = read32(header.data + OMNI_WAV_FMT_RATE_AT);
  const std::uint16_t block = read16(header.data + OMNI_WAV_FMT_BLOCK_AT);
  const std::uint16_t bits = read16(header.data + OMNI_WAV_FMT_BITS_AT);
  if (format == OMNI_WAV_FORMAT_EXTENSIBLE) {
    if (header.size < OMNI_WAV_FMT_EXTENSIBLE_BYTES) return "the format chunk is too short";
    format = read16(header.data + OMNI_WAV_FMT_SUBFORMAT_AT);
  }
  if (!is_supported(format, bits)) {
    return "only PCM 16 or 24 bit and 32-bit float are supported";
  }
  if (channels != 1 && channels != 2) return "only mono and stereo are supported";
  if (rate != OMNI_WAV_RATE_CD_HZ && rate != OMNI_SAMPLE_RATE_HZ) {
    return "only 44.1 and 48 kHz are supported";
  }
  const std::size_t width = bits / 8U;
  if (block != width * channels) return "the block size does not match the format";
  if (samples.size % block != 0) return "the data ends partway through a sample";

  out.rate = rate;
  out.samples.clear();
  out.samples.reserve(samples.size / block);
  for (std::size_t frame = 0; frame < samples.size; frame += block) {
    float sum = 0.0F;
    for (std::size_t c = 0; c < channels; ++c) {
      sum += sample_at(samples.data + frame + c * width, format, bits);
    }
    if (!std::isfinite(sum)) return "a sample is not a finite number";
    out.samples.push_back(sum / static_cast<float>(channels));
  }
  return "";
}

std::vector<std::uint8_t> encode_wav24(const Audio& audio) {
  std::vector<std::uint8_t> out;
  const auto text = [&](const char* s) { out.insert(out.end(), s, s + 4); };
  const auto put = [&](std::uint32_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
      out.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
    }
  };
  const auto data_size = static_cast<std::uint32_t>(audio.samples.size() * OMNI_WAV_OUT_BYTES);
  text("RIFF");
  put(4 + 2 * OMNI_WAV_CHUNK_HEADER_BYTES + OMNI_WAV_FMT_BYTES + data_size + (data_size & 1U), 4);
  text("WAVE");
  text("fmt ");
  put(OMNI_WAV_FMT_BYTES, 4);
  put(OMNI_WAV_FORMAT_PCM, 2);
  put(1, 2);
  put(audio.rate, 4);
  put(audio.rate * OMNI_WAV_OUT_BYTES, 4);
  put(OMNI_WAV_OUT_BYTES, 2);
  put(OMNI_WAV_OUT_BITS, 2);
  text("data");
  put(data_size, 4);
  for (const float sample : audio.samples) {
    const std::int64_t rounded = std::llround(static_cast<double>(sample) * OMNI_WAV_FULL_SCALE_24);
    const std::int64_t value =
        std::clamp<std::int64_t>(rounded, -OMNI_WAV_FULL_SCALE_24, OMNI_WAV_FULL_SCALE_24 - 1);
    put(static_cast<std::uint32_t>(value), OMNI_WAV_OUT_BYTES);
  }
  if ((data_size & 1U) != 0) out.push_back(0);
  return out;
}

}  // namespace omni::pc
