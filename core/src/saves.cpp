#include "omni/saves.hpp"

#include "bytes.hpp"
#include "omni/message.hpp"

namespace omni {
namespace {

constexpr std::uint8_t kMarker[] = OMNI_SAVE_MARKER;
static_assert(sizeof kMarker == OMNI_SAVE_MARKER_BYTES, "the marker and its size must agree");
static_assert(OMNI_SAVE_SLOTS == 2, "the newest slot and the one to write alternate");

// A slot holds the marker, the sequence number, the record's length, the record
// and a checksum of everything between the marker and itself.
struct Slot {
  std::uint32_t sequence;
  const std::uint8_t* record;
  std::size_t size;
};

// Whether the slot is complete and undamaged. It says nothing about the record.
bool intact(const std::uint8_t* data, std::size_t size, Slot& out) {
  ByteReader reader(data, size);
  for (const std::uint8_t byte : kMarker) {
    if (reader.u8() != byte) return false;
  }
  out.sequence = reader.u32();
  out.size = reader.u16();
  if (out.size > OMNI_RECORD_MAX_BYTES) return false;
  out.record = reader.bytes(out.size);
  const std::uint32_t checksum = reader.u32();
  return reader.ok() &&
         checksum == crc32(0, data + OMNI_SAVE_MARKER_BYTES,
                           OMNI_SAVE_HEADER_BYTES - OMNI_SAVE_MARKER_BYTES + out.size);
}

// Erased flash reads as all ones, and a new file as all zeros.
bool never_written(const std::uint8_t* data, std::size_t size) {
  if (data[0] != 0x00 && data[0] != OMNI_ERASED_BYTE) return false;
  for (std::size_t i = 1; i < size; ++i) {
    if (data[i] != data[0]) return false;
  }
  return true;
}

// Sequence numbers wrap around, so the newer one is the one a short way ahead.
bool newer(std::uint32_t a, std::uint32_t b) { return a != b && a - b < OMNI_SAVE_SEQUENCE_HALF; }

}  // namespace

Saves::Found Saves::load(Config& out) {
  Config config = {};
  bool written = false;
  bool any_intact = false;
  bool any_valid = false;
  std::uint32_t last_sequence = 0;  // Of all intact slots.
  std::uint32_t valid_sequence = 0;
  std::uint8_t intact_slot = 1;  // So that a first save goes to slot 0.
  std::uint8_t valid_slot = 0;

  for (std::uint8_t at = 0; at < OMNI_SAVE_SLOTS; ++at) {
    if (!memory_.read(at, slot_, sizeof slot_)) {
      written = true;
      continue;
    }
    if (never_written(slot_, sizeof slot_)) continue;
    written = true;
    Slot slot = {};
    if (!intact(slot_, sizeof slot_, slot)) continue;
    if (!any_intact || newer(slot.sequence, last_sequence)) {
      last_sequence = slot.sequence;
      intact_slot = at;
    }
    any_intact = true;
    if (any_valid && !newer(slot.sequence, valid_sequence)) continue;
    // Writes `config` only if the record passes today's rules.
    if (read_record(slot.record, slot.size, config)) {
      any_valid = true;
      valid_sequence = slot.sequence;
      valid_slot = at;
    }
  }

  sequence_ = last_sequence;
  newest_ = any_valid ? valid_slot : intact_slot;
  if (any_valid) {
    out = config;
    return Found::kConfig;
  }
  if (any_intact) return Found::kRejected;
  return written ? Found::kUnreadable : Found::kNothing;
}

void Saves::start(const Config& config) {
  const std::size_t record =
      write_record(config, slot_ + OMNI_SAVE_HEADER_BYTES, sizeof slot_ - OMNI_SAVE_HEADER_BYTES);
  ByteWriter header(slot_, OMNI_SAVE_HEADER_BYTES);
  header.bytes(kMarker, sizeof kMarker);
  header.u32(sequence_ + 1);
  header.u16(static_cast<std::uint16_t>(record));

  const std::size_t end = OMNI_SAVE_HEADER_BYTES + record;
  ByteWriter checksum(slot_ + end, sizeof slot_ - end);
  checksum.u32(crc32(0, slot_ + OMNI_SAVE_MARKER_BYTES, end - OMNI_SAVE_MARKER_BYTES));
  memory_.start_write(newest_ ^ 1U, slot_, end + OMNI_MESSAGE_CRC_BYTES);
}

SaveMemory::Progress Saves::step() {
  const SaveMemory::Progress progress = memory_.continue_write();
  if (progress == SaveMemory::Progress::kDone) {
    newest_ ^= 1U;
    ++sequence_;
  }
  return progress;
}

}  // namespace omni
