#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "bytes.hpp"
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
