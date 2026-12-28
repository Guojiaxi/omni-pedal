#pragma once

#include <cstddef>
#include <cstdint>

#include "omni/config.hpp"
#include "omni/defines.h"
#include "omni/engine.hpp"

namespace omni {

// The values travel over Links: see docs/messages.md. Never renumber them.
enum class MessageType : std::uint8_t {
  kUpload = 0x01,
  kStatusRequest = 0x02,
  kSaved = 0x81,
  kNotSaved = 0x82,
  kRejected = 0x83,
  kDamaged = 0x84,
  kBusy = 0x85,
  kStatus = 0x86,
};

enum class Damage : std::uint8_t { kChecksum = 1, kStalled = 2 };

// A message as received. `contents` points into the reader that produced it.
struct Message {
  MessageType type = MessageType::kUpload;
  std::uint16_t id = 0;
  const std::uint8_t* contents = nullptr;
  std::size_t size = 0;
};

// Finds messages in a stream of bytes. Bytes outside a message are ignored.
class MessageReader {
 public:
  enum class Event : std::uint8_t {
    kNone,
    kMessage,
    kTooLarge,     // More contents than any Config may have.
    kUnsupported,  // Complete and undamaged, but of another protocol version.
    kBadChecksum,
    kStalled,
  };

  // `now_ms` may wrap around.
  Event push(std::uint8_t byte, std::uint32_t now_ms);
  // Call regularly, so that a message that stops partway is noticed.
  Event check_stall(std::uint32_t now_ms);

  // True once a marker has arrived and until that message ends or stalls.
  [[nodiscard]] bool partway() const { return phase_ != Phase::kMarker; }

  // After any event but kNone, until the next push(). After kBadChecksum and
  // kStalled only the ID is set, and it may itself be damaged.
  [[nodiscard]] const Message& message() const { return message_; }

 private:
  enum class Phase : std::uint8_t { kMarker, kHeader, kContents, kChecksum };

  Message message_;
  std::uint8_t header_[OMNI_MESSAGE_HEADER_BYTES] = {};
  std::uint8_t contents_[OMNI_CONFIG_MAX_BYTES] = {};
  std::uint32_t last_byte_ms_ = 0;
  std::uint32_t crc_ = 0;
  std::uint32_t wanted_crc_ = 0;
  std::uint16_t filled_ = 0;  // Bytes of the current phase.
  Phase phase_ = Phase::kMarker;
};

// Writes a whole message. Returns its size, or 0 if `capacity` is too small.
std::size_t write_message(MessageType type, std::uint16_t id, const std::uint8_t* contents,
                          std::size_t size, std::uint8_t* out, std::size_t capacity);

// Why an Upload was refused, on the wire. Below 64 it is a ConfigError, from 64
// to 79 a LoadResult plus 64.
struct Rejection {
  static constexpr std::uint8_t kLoadBase = 64;
  static constexpr std::uint8_t kUnsupported = 80;

  std::uint8_t reason = 0;
  std::int8_t effect = ConfigFault::kNoEffect;
  std::uint16_t offset = 0;
  std::string_view key;  // When read back, points into the message.
};
std::string_view describe(const Rejection& rejection);

enum class NoConfig : std::uint8_t {
  kActive = 0,
  kNeverSaved = 1,
  kUnreadable = 2,
  kRejected = 3,
  kSkipped = 4,
};

struct Status {
  NoConfig why_none = NoConfig::kNeverSaved;
  bool saved = false;
  bool engaged = false;
  bool nine_volts = false;
  Config config = {};  // Only if why_none is kActive.
};

// Each write_ function returns the bytes written, or 0 if `capacity` is too
// small. Each read_ function checks everything and writes `out` only on success.
std::size_t write_record(const Config& config, std::uint8_t* out, std::size_t capacity);
bool read_record(const std::uint8_t* data, std::size_t size, Config& out);
std::size_t write_rejection(const Rejection& rejection, std::uint8_t* out, std::size_t capacity);
bool read_rejection(const std::uint8_t* data, std::size_t size, Rejection& out);
std::size_t write_status(const Status& status, std::uint8_t* out, std::size_t capacity);
bool read_status(const std::uint8_t* data, std::size_t size, Status& out);

// CRC-32 as in zlib. Start with 0 and pass the result back in to continue.
std::uint32_t crc32(std::uint32_t crc, const std::uint8_t* data, std::size_t size);

}  // namespace omni
