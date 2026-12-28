#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace omni::pc {

struct Audio {
  std::uint32_t rate = 0;
  std::vector<float> samples;  // Mono.
};

// Reads PCM 16 or 24 bit or 32-bit float, mono or stereo, at 44.1 or 48 kHz.
// Stereo is averaged. Returns an empty string, or what is wrong with the file.
std::string_view decode_wav(const std::uint8_t* data, std::size_t size, Audio& out);

// Mono 24-bit. Samples past full scale are clipped.
std::vector<std::uint8_t> encode_wav24(const Audio& audio);

// Windowed-sinc resampling of a whole recording.
std::vector<float> resample(const std::vector<float>& in, std::uint32_t from, std::uint32_t to);

}  // namespace omni::pc
