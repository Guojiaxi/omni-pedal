#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>

#include "bytes.hpp"
#include "omni/control.hpp"
#include "omni/saves.hpp"

// Two slots that keep their contents between Saves objects, as flash does over a
// power cycle. A write moves `step` bytes for each call of continue_write().
struct FakeMemory final : omni::SaveMemory {
  Bytes slots[2] = {Bytes(OMNI_SAVE_SLOT_BYTES, 0xFF), Bytes(OMNI_SAVE_SLOT_BYTES, 0xFF)};
  std::size_t step = 16;
  bool fail_writes = false;  // Leaves half a write behind.
  bool fail_reads = false;

  const std::uint8_t* data = nullptr;
  std::size_t size = 0;
  std::size_t done = 0;
  std::size_t slot = 0;
  int writes = 0;

  bool read(std::size_t at, std::uint8_t* out, std::size_t count) override {
    if (fail_reads) return false;
    std::memcpy(out, slots[at].data(), count);
    return true;
  }
  void start_write(std::size_t at, const std::uint8_t* bytes, std::size_t count) override {
    slot = at;
    data = bytes;
    size = count;
    done = 0;
    ++writes;
  }
  Progress continue_write() override {
    const std::size_t end = fail_writes ? size / 2 : size;
    const std::size_t count = std::min(step, end - done);
    std::memcpy(slots[slot].data() + done, data + done, count);
    done += count;
    if (done < end) return Progress::kWorking;
    return fail_writes ? Progress::kFailed : Progress::kDone;
  }
};

// A Link whose two directions are just buffers.
struct FakeLink final : omni::Link {
  std::deque<std::uint8_t> in;    // Waiting for Omni to read.
  Bytes out;                      // What Omni has written.
  std::size_t accept = SIZE_MAX;  // The most that one write() takes.

  void send(const Bytes& bytes) { in.insert(in.end(), bytes.begin(), bytes.end()); }

  std::size_t read(std::uint8_t* to, std::size_t capacity) override {
    std::size_t count = 0;
    while (count < capacity && !in.empty()) {
      to[count++] = in.front();
      in.pop_front();
    }
    return count;
  }
  std::size_t write(const std::uint8_t* from, std::size_t size) override {
    const std::size_t count = std::min(size, accept);
    out.insert(out.end(), from, from + count);
    return count;
  }
};
