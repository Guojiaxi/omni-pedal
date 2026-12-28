#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "omni/defines.h"

namespace omni {

static_assert(sizeof(float) == OMNI_WORD_BYTES, "a float travels as its four bytes");

// Writes little-endian fields one byte at a time, on any processor. After a
// field that does not fit, nothing more is written and size() is 0.
class ByteWriter {
 public:
  ByteWriter(std::uint8_t* out, std::size_t capacity) : out_(out), capacity_(capacity) {}

  void u8(std::uint8_t value) {
    if (full_ || size_ == capacity_) {
      full_ = true;
    } else {
      out_[size_++] = value;
    }
  }
  void u16(std::uint16_t value) { number(value, OMNI_HALF_BYTES); }
  void u32(std::uint32_t value) { number(value, OMNI_WORD_BYTES); }
  void f32(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    u32(bits);
  }
  void bytes(const void* data, std::size_t size) {
    const auto* from = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i) u8(from[i]);
  }

  [[nodiscard]] std::size_t size() const { return full_ ? 0 : size_; }

 private:
  void number(std::uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) u8(static_cast<std::uint8_t>(value >> (8U * i)));
  }

  std::uint8_t* out_;
  std::size_t capacity_;
  std::size_t size_ = 0;
  bool full_ = false;
};

// The reverse. A field that runs past the end reads as zero and clears ok().
class ByteReader {
 public:
  ByteReader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

  std::uint8_t u8() {
    const std::uint8_t* at = bytes(1);
    return at ? *at : 0;
  }
  std::uint16_t u16() { return static_cast<std::uint16_t>(number(OMNI_HALF_BYTES)); }
  std::uint32_t u32() { return number(OMNI_WORD_BYTES); }
  float f32() {
    const std::uint32_t bits = u32();
    float value = 0.0F;
    std::memcpy(&value, &bits, sizeof value);
    return value;
  }
  // The next `count` bytes, or null if there are not that many.
  const std::uint8_t* bytes(std::size_t count) {
    if (!ok_ || count > size_ - pos_) {
      ok_ = false;
      return nullptr;
    }
    const std::uint8_t* at = data_ + pos_;
    pos_ += count;
    return at;
  }
  std::string_view text(std::size_t count) {
    const std::uint8_t* at = bytes(count);
    if (!at) return {};
    // Text travels as bytes, and char may alias any of them.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return {reinterpret_cast<const char*>(at), count};
  }

  [[nodiscard]] bool ok() const { return ok_; }
  [[nodiscard]] std::size_t left() const { return size_ - pos_; }
  // Every field was there and nothing is left over.
  [[nodiscard]] bool done() const { return ok_ && pos_ == size_; }

 private:
  std::uint32_t number(unsigned count) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) value |= static_cast<std::uint32_t>(u8()) << (8U * i);
    return value;
  }

  const std::uint8_t* data_;
  std::size_t size_;
  std::size_t pos_ = 0;
  bool ok_ = true;
};

}  // namespace omni
