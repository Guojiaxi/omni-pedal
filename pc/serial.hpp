#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "omni/control.hpp"

namespace omni::pc {

// A serial device as a Link: a Seed3 on USB, or either end of the simulator's
// pseudo-terminal. Bytes pass through as they are and no call blocks.
class SerialLink final : public omni::Link {
 public:
  SerialLink() = default;
  ~SerialLink() override;
  SerialLink(const SerialLink&) = delete;
  SerialLink& operator=(const SerialLink&) = delete;

  // Opens a device, and drops whatever was already waiting to be read. False
  // leaves the reason in errno.
  bool open(const std::string& path);
  // Takes over a descriptor that is already set up and non-blocking.
  void adopt(int fd);

  std::size_t read(std::uint8_t* out, std::size_t capacity) override;
  std::size_t write(const std::uint8_t* data, std::size_t size) override;

  // Returns when there is something to read, or room to write, or after
  // `timeout_ms`.
  void wait(bool to_write, int timeout_ms) const;

 private:
  void close();

  int fd_ = -1;
};

// Turns off echo, line editing and every translation of the bytes.
bool make_raw(int fd);

}  // namespace omni::pc
