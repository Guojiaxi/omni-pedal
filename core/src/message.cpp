#include "omni/message.hpp"

#include <cstring>

#include "bytes.hpp"

namespace omni {
namespace {

constexpr std::uint8_t kMarker[] = OMNI_MESSAGE_MARKER;
static_assert(sizeof kMarker == OMNI_MESSAGE_MARKER_BYTES, "the marker and its size must agree");
// So a byte that breaks off a partial marker can only be the start of a new one.
static_assert(kMarker[0] != kMarker[1] && kMarker[0] != kMarker[2] && kMarker[0] != kMarker[3],
              "MessageReader needs a first byte that does not repeat");

// Offsets into the header that follows the marker.
constexpr std::size_t kVersionAt = 0;
constexpr std::size_t kTypeAt = 1;
constexpr std::size_t kIdAt = 2;
constexpr std::size_t kLengthAt = 4;
constexpr std::size_t kContentsAt = OMNI_MESSAGE_MARKER_BYTES + OMNI_MESSAGE_HEADER_BYTES;
constexpr std::size_t kMaxLength = 0xFFFF;  // The most the length field holds.

std::uint16_t half_at(const std::uint8_t* at) { return ByteReader(at, OMNI_HALF_BYTES).u16(); }

bool known_reason(std::uint8_t reason) {
  const auto config = [](ConfigError error) { return static_cast<std::uint8_t>(error); };
  const auto load = [](LoadResult result) {
    return static_cast<std::uint8_t>(Rejection::kLoadBase + static_cast<std::uint8_t>(result));
  };
  return (reason >= config(ConfigError::kTooLarge) && reason <= config(ConfigError::kOutOfRange)) ||
         (reason >= load(LoadResult::kTooMuchProcessor) && reason <= load(LoadResult::kMismatch)) ||
         reason == Rejection::kUnsupported;
}

}  // namespace

std::uint32_t crc32(std::uint32_t crc, const std::uint8_t* data, std::size_t size) {
  // Bit by bit, because a table would cost 1 KB and messages are small.
  crc = ~crc;
  for (std::size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1U) ^ (OMNI_CRC32_POLYNOMIAL & (0U - (crc & 1U)));
    }
  }
  return ~crc;
}

MessageReader::Event MessageReader::push(std::uint8_t byte, std::uint32_t now_ms) {
  const Event stalled = check_stall(now_ms);
  last_byte_ms_ = now_ms;

  switch (phase_) {
    case Phase::kMarker:
      if (byte == kMarker[filled_]) {
        ++filled_;
      } else {
        filled_ = byte == kMarker[0] ? 1 : 0;
      }
      if (filled_ == OMNI_MESSAGE_MARKER_BYTES) {
        phase_ = Phase::kHeader;
        filled_ = 0;
        crc_ = 0;
      }
      // The byte that shows a stall can only belong to the next marker.
      return stalled;

    case Phase::kHeader: {
      header_[filled_++] = byte;
      crc_ = crc32(crc_, &byte, 1);
      if (filled_ < OMNI_MESSAGE_HEADER_BYTES) return Event::kNone;
      const std::uint16_t length = half_at(header_ + kLengthAt);
      message_ = {static_cast<MessageType>(header_[kTypeAt]), half_at(header_ + kIdAt), nullptr, 0};
      filled_ = 0;
      if (length > OMNI_CONFIG_MAX_BYTES) {
        phase_ = Phase::kMarker;
        return Event::kTooLarge;
      }
      message_.contents = contents_;
      message_.size = length;
      wanted_crc_ = 0;
      phase_ = length != 0 ? Phase::kContents : Phase::kChecksum;
      return Event::kNone;
    }

    case Phase::kContents:
      contents_[filled_++] = byte;
      crc_ = crc32(crc_, &byte, 1);
      if (filled_ == message_.size) {
        phase_ = Phase::kChecksum;
        filled_ = 0;
      }
      return Event::kNone;

    case Phase::kChecksum:
      wanted_crc_ |= static_cast<std::uint32_t>(byte) << (8U * filled_);
      if (++filled_ < OMNI_MESSAGE_CRC_BYTES) return Event::kNone;
      phase_ = Phase::kMarker;
      filled_ = 0;
      if (wanted_crc_ != crc_) {
        message_ = {MessageType::kUpload, message_.id, nullptr, 0};
        return Event::kBadChecksum;
      }
      return header_[kVersionAt] == OMNI_PROTOCOL_VERSION ? Event::kMessage : Event::kUnsupported;
  }
  return Event::kNone;
}

MessageReader::Event MessageReader::check_stall(std::uint32_t now_ms) {
  // Unsigned subtraction, so that the clock may wrap around.
  if (phase_ == Phase::kMarker || now_ms - last_byte_ms_ <= OMNI_MESSAGE_STALL_MS) {
    return Event::kNone;
  }
  const bool has_id = phase_ != Phase::kHeader || filled_ >= kIdAt + OMNI_HALF_BYTES;
  message_ = {};
  if (has_id) message_.id = half_at(header_ + kIdAt);
  phase_ = Phase::kMarker;
  filled_ = 0;
  return Event::kStalled;
}

std::size_t write_message(MessageType type, std::uint16_t id, const std::uint8_t* contents,
                          std::size_t size, std::uint8_t* out, std::size_t capacity) {
  if (size > kMaxLength || capacity < OMNI_MESSAGE_OVERHEAD_BYTES + size) return 0;
  // First, and with memmove, because the contents may already be in place.
  if (size != 0) std::memmove(out + kContentsAt, contents, size);

  ByteWriter header(out, kContentsAt);
  header.bytes(kMarker, sizeof kMarker);
  header.u8(OMNI_PROTOCOL_VERSION);
  header.u8(static_cast<std::uint8_t>(type));
  header.u16(id);
  header.u16(static_cast<std::uint16_t>(size));

  const std::size_t checked = OMNI_MESSAGE_HEADER_BYTES + size;
  ByteWriter checksum(out + kContentsAt + size, OMNI_MESSAGE_CRC_BYTES);
  checksum.u32(crc32(0, out + OMNI_MESSAGE_MARKER_BYTES, checked));
  return OMNI_MESSAGE_OVERHEAD_BYTES + size;
}

std::string_view describe(const Rejection& rejection) {
  if (rejection.reason == Rejection::kUnsupported) {
    return "Omni does not know that message type or protocol version";
  }
  if (rejection.reason >= Rejection::kLoadBase) {
    return describe(static_cast<LoadResult>(rejection.reason - Rejection::kLoadBase));
  }
  return describe(static_cast<ConfigError>(rejection.reason));
}

std::size_t write_record(const Config& config, std::uint8_t* out, std::size_t capacity) {
  ByteWriter record(out, capacity);
  record.u8(OMNI_RECORD_VERSION);
  record.u8(static_cast<std::uint8_t>(config.layout));
  const std::string_view name(config.name);
  record.u8(static_cast<std::uint8_t>(name.size()));
  record.bytes(name.data(), name.size());
  record.u8(config.effect_count);
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    const EffectConfig& effect = config.effects[i];
    const std::uint8_t count = spec(effect.type).param_count;
    record.u8(static_cast<std::uint8_t>(effect.type));
    record.u8(count);
    for (std::size_t p = 0; p < count; ++p) record.f32(effect.values[p]);
  }
  return record.size();
}

bool read_record(const std::uint8_t* data, std::size_t size, Config& out) {
  ByteReader record(data, size);
  Config config = {};
  if (record.u8() != OMNI_RECORD_VERSION) return false;
  if (record.u8() != static_cast<std::uint8_t>(LayoutId::kStandard)) return false;
  config.layout = LayoutId::kStandard;

  const std::string_view name = record.text(record.u8());
  if (!valid_name(name)) return false;
  std::memcpy(config.name, name.data(), name.size());

  config.effect_count = record.u8();
  if (config.effect_count < 1 || config.effect_count > OMNI_CONFIG_MAX_EFFECTS) return false;
  for (std::size_t i = 0; i < config.effect_count; ++i) {
    EffectConfig& effect = config.effects[i];
    const std::uint8_t type = record.u8();
    if (type >= kEffectTypeCount) return false;
    effect.type = static_cast<EffectType>(type);
    const std::uint8_t count = spec(effect.type).param_count;
    if (record.u8() != count) return false;
    for (std::size_t p = 0; p < count; ++p) effect.values[p] = record.f32();
    if (!record.ok()) return false;
    for (std::size_t p = 0; p < count; ++p) {
      if (!in_range(effect, p)) return false;
    }
  }
  if (!record.done()) return false;
  out = config;
  return true;
}

std::size_t write_rejection(const Rejection& rejection, std::uint8_t* out, std::size_t capacity) {
  ByteWriter writer(out, capacity);
  writer.u8(rejection.reason);
  writer.u8(static_cast<std::uint8_t>(rejection.effect));  // kNoEffect becomes FF.
  writer.u16(rejection.offset);
  writer.u8(static_cast<std::uint8_t>(rejection.key.size()));
  writer.bytes(rejection.key.data(), rejection.key.size());
  return writer.size();
}

bool read_rejection(const std::uint8_t* data, std::size_t size, Rejection& out) {
  ByteReader reader(data, size);
  Rejection rejection;
  rejection.reason = reader.u8();
  const std::uint8_t effect = reader.u8();
  rejection.offset = reader.u16();
  rejection.key = reader.text(reader.u8());
  if (!reader.done() || !known_reason(rejection.reason)) return false;
  if (effect != OMNI_REJECTION_NO_EFFECT) {
    if (effect >= OMNI_CONFIG_MAX_EFFECTS) return false;
    rejection.effect = static_cast<std::int8_t>(effect);
  }
  for (const char c : rejection.key) {
    if (c < OMNI_ASCII_FIRST_PRINTABLE || c > OMNI_ASCII_LAST_PRINTABLE) return false;
  }
  out = rejection;
  return true;
}

std::size_t write_status(const Status& status, std::uint8_t* out, std::size_t capacity) {
  const bool active = status.why_none == NoConfig::kActive;
  unsigned flags = 0;
  if (active) flags |= OMNI_STATUS_ACTIVE;
  if (active && status.saved) flags |= OMNI_STATUS_SAVED;
  if (status.engaged) flags |= OMNI_STATUS_ENGAGED;
  if (status.nine_volts) flags |= OMNI_STATUS_NINE_VOLTS;

  ByteWriter header(out, capacity);
  header.u8(static_cast<std::uint8_t>(flags));
  header.u8(static_cast<std::uint8_t>(status.why_none));
  if (header.size() == 0 || !active) return header.size();
  const std::size_t record =
      write_record(status.config, out + header.size(), capacity - header.size());
  return record == 0 ? 0 : header.size() + record;
}

bool read_status(const std::uint8_t* data, std::size_t size, Status& out) {
  ByteReader reader(data, size);
  const unsigned flags = reader.u8();
  const std::uint8_t why = reader.u8();
  constexpr unsigned kKnownFlags =
      OMNI_STATUS_ACTIVE | OMNI_STATUS_SAVED | OMNI_STATUS_ENGAGED | OMNI_STATUS_NINE_VOLTS;
  if (!reader.ok() || (flags & ~kKnownFlags) != 0 ||
      why > static_cast<std::uint8_t>(NoConfig::kSkipped)) {
    return false;
  }

  Status status;
  status.why_none = static_cast<NoConfig>(why);
  status.saved = (flags & OMNI_STATUS_SAVED) != 0;
  status.engaged = (flags & OMNI_STATUS_ENGAGED) != 0;
  status.nine_volts = (flags & OMNI_STATUS_NINE_VOLTS) != 0;
  const bool active = status.why_none == NoConfig::kActive;
  if (((flags & OMNI_STATUS_ACTIVE) != 0) != active || (status.saved && !active)) return false;
  if (active) {
    const std::size_t left = reader.left();
    if (!read_record(reader.bytes(left), left, status.config)) return false;
  } else if (!reader.done()) {
    return false;
  }
  out = status;
  return true;
}

}  // namespace omni
