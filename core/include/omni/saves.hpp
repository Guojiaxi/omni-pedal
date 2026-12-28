#pragma once

#include <cstddef>
#include <cstdint>

#include "omni/config.hpp"
#include "omni/defines.h"

namespace omni {

// Two slots of memory that keep their contents without power. Each Platform
// supplies its own. No call may block.
class SaveMemory {
 public:
  enum class Progress : std::uint8_t { kWorking, kDone, kFailed };

  SaveMemory() = default;
  virtual ~SaveMemory() = default;
  SaveMemory(const SaveMemory&) = delete;
  SaveMemory& operator=(const SaveMemory&) = delete;

  // Reads the start of a slot. False if it cannot be read.
  virtual bool read(std::size_t slot, std::uint8_t* out, std::size_t size) = 0;
  // Starts replacing a slot. `data` stays valid until continue_write() returns
  // something other than kWorking.
  virtual void start_write(std::size_t slot, const std::uint8_t* data, std::size_t size) = 0;
  // Does one small step of the write.
  virtual Progress continue_write() = 0;
};

// Keeps the last Config through power loss, at any moment. A slot counts only
// if it is complete and undamaged, and a save never touches the slot that holds
// the newest Config.
class Saves {
 public:
  // kRejected: a slot is complete, but its Config breaks a rule.
  enum class Found : std::uint8_t { kConfig, kNothing, kUnreadable, kRejected };

  explicit Saves(SaveMemory& memory) : memory_(memory) {}

  // At power-up, before the first save. Gives the newest valid Config. Without
  // one: kNothing if neither slot was ever written, kRejected if a slot is
  // complete but no Config in one passes the rules, and otherwise kUnreadable.
  Found load(Config& out);

  void start(const Config& config);
  // Call until it returns something other than kWorking.
  SaveMemory::Progress step();

 private:
  SaveMemory& memory_;
  std::uint8_t slot_[OMNI_SAVE_SLOT_BYTES] = {};
  std::uint32_t sequence_ = 0;  // The latest that a complete slot holds.
  std::uint8_t newest_ = 1;     // The slot that the next save leaves alone.
};

}  // namespace omni
