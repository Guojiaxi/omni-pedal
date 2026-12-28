#pragma once

#include <cstddef>
#include <cstdint>

#include "omni/defines.h"
#include "omni/engine.hpp"
#include "omni/message.hpp"
#include "omni/saves.hpp"

namespace omni {

// Carries bytes and knows nothing about them. Each Platform supplies one for
// each way of reaching Omni. No call may block.
class Link {
 public:
  Link() = default;
  Link(const Link&) = delete;
  Link& operator=(const Link&) = delete;

  // Returns how many bytes were read, or 0 if none are waiting.
  virtual std::size_t read(std::uint8_t* out, std::size_t capacity) = 0;
  // Returns how many bytes were accepted, which may be fewer than `size`.
  virtual std::size_t write(const std::uint8_t* data, std::size_t size) = 0;

 protected:
  ~Link() = default;  // Not virtual, as for SaveMemory.
};

// What the Platform knows about the pedal's front panel and power.
struct Panel {
  bool engaged;
  bool nine_volts;
};

// The main loop's side of Omni: loads the saved Config, answers Links, and
// takes each Upload through the steps in docs/design.md, "Verifying and
// changing a Config".
class Control {
 public:
  Control(Engine& engine, SaveMemory& memory, Link* const* links, std::size_t link_count);

  // Once, at power-up. `skip_saved` follows repeated watchdog resets.
  void start(bool skip_saved);

  // Main loop. Does a bounded amount of work and never waits.
  void poll(std::uint32_t now_ms, Panel panel);

  [[nodiscard]] Status status(Panel panel) const;

 private:
  // One Upload at a time, over all Links together.
  enum class Phase : std::uint8_t { kIdle, kChanging, kSaving };

  struct Port {
    Link* link = nullptr;
    MessageReader reader;
    // Room for an Upload's result behind a reply that is still going out.
    std::uint8_t reply[OMNI_REPLY_BUFFER_BYTES] = {};
    std::size_t reply_size = 0;
    std::size_t reply_sent = 0;
  };

  static bool listening(const Port& port);
  // Takes the Upload in progress to its reply.
  void advance_upload();
  void handle(std::size_t port_index, MessageReader::Event event, Panel panel);
  void upload(std::size_t port_index, const Message& message);

  Engine& engine_;
  Saves saves_;
  Port ports_[OMNI_MAX_LINKS];
  std::size_t port_count_;
  Config active_ = {};
  NoConfig why_none_ = NoConfig::kNeverSaved;
  bool saved_ = false;
  Phase phase_ = Phase::kIdle;
  std::uint8_t upload_port_ = 0;
  std::uint16_t upload_id_ = 0;
};

}  // namespace omni
