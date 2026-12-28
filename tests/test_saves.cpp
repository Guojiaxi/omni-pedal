#include <cstring>
#include <string>

#include "check.hpp"
#include "fakes.hpp"
#include "omni/message.hpp"
#include "omni/saves.hpp"

using omni::Config;
using omni::SaveMemory;
using omni::Saves;
using Found = omni::Saves::Found;

namespace {

Config named(const std::string& name) {
  Config c = {};
  std::memcpy(c.name, name.data(), name.size());
  c.effect_count = 1;
  c.effects[0] = {omni::EffectType::kDelay, {350.0F, 0.5F, 0.25F}};
  return c;
}

SaveMemory::Progress finish(Saves& saves) {
  SaveMemory::Progress progress = SaveMemory::Progress::kWorking;
  while (progress == SaveMemory::Progress::kWorking) progress = saves.step();
  return progress;
}

// A power-up, then one whole save.
void save(FakeMemory& memory, const std::string& name) {
  Saves saves(memory);
  Config ignored = {};
  saves.load(ignored);
  saves.start(named(name));
  CHECK(finish(saves) == SaveMemory::Progress::kDone);
}

// What a power-up finds: the name of the Config, or why there is none.
std::string load(FakeMemory& memory) {
  Saves saves(memory);
  Config c = named("untouched");
  const Found found = saves.load(c);
  if (found != Found::kConfig) CHECK(std::strcmp(c.name, "untouched") == 0);
  switch (found) {
    case Found::kConfig: return c.name;
    case Found::kNothing: return "(nothing)";
    case Found::kUnreadable: return "(unreadable)";
    case Found::kRejected: return "(rejected)";
  }
  return "?";
}

// Power-up, then a save that stops after `bytes` bytes. With `erased`, the rest
// of the slot reads as erased flash; otherwise it keeps what it held.
void cut_save(FakeMemory& memory, const std::string& name, std::size_t bytes, bool erased) {
  Saves saves(memory);
  Config ignored = {};
  saves.load(ignored);
  saves.start(named(name));
  memory.step = 1;
  for (std::size_t i = 0; i < bytes; ++i) saves.step();
  if (erased) {
    Bytes& slot = memory.slots[memory.slot];
    std::fill(slot.begin() + static_cast<std::ptrdiff_t>(bytes), slot.end(), 0xFF);
  }
  memory.step = 16;
}

// The bytes that saving `name` writes.
std::size_t write_size(const std::string& name) {
  FakeMemory memory;
  save(memory, name);
  return memory.size;
}

// A slot laid out by hand: marker, sequence, record length, record, checksum.
Bytes slot_with(std::uint32_t sequence, const Bytes& record) {
  Bytes body;
  for (unsigned i = 0; i < 4; ++i) body.push_back(static_cast<std::uint8_t>(sequence >> (8 * i)));
  body.push_back(static_cast<std::uint8_t>(record.size()));
  body.push_back(0);
  body = body + record;
  const std::uint32_t crc = omni::crc32(0, body.data(), body.size());
  Bytes slot = Bytes{0x4F, 0x4D, 0x53, 0x56} + body;
  for (unsigned i = 0; i < 4; ++i) slot.push_back(static_cast<std::uint8_t>(crc >> (8 * i)));
  slot.resize(OMNI_SAVE_SLOT_BYTES, 0xFF);
  return slot;
}

Bytes record_of(const std::string& name) {
  Bytes out(OMNI_RECORD_MAX_BYTES);
  out.resize(omni::write_record(named(name), out.data(), out.size()));
  return out;
}

}  // namespace

TEST(a_saved_config_survives_a_power_cycle) {
  FakeMemory memory;
  CHECK(load(memory) == "(nothing)");
  for (const char* name : {"one", "two", "three", "four"}) {
    save(memory, name);
    CHECK(load(memory) == name);
  }
}

TEST(power_lost_after_any_byte_of_a_save_leaves_the_old_config_or_the_new) {
  // Shorter, equal and longer than what the slot being written held before.
  for (const char* next : {"n", "newer", "a much longer name than before"}) {
    const std::size_t size = write_size(next);
    for (const bool erased : {false, true}) {
      for (std::size_t bytes = 0; bytes <= size; ++bytes) {
        FakeMemory memory;
        save(memory, "older");
        save(memory, "previous");
        cut_save(memory, next, bytes, erased);
        const std::string found = load(memory);
        CHECK(found == "previous" || found == next);
        if (bytes == 0) CHECK(found == "previous");
        if (bytes == size) CHECK(found == next);
        // And the pedal can save again.
        save(memory, "after");
        CHECK(load(memory) == "after");
      }
    }
  }
}

TEST(two_interrupted_saves_in_a_row_leave_the_old_config) {
  const std::size_t size = write_size("lost");
  for (std::size_t one = 0; one < size; one += 3) {
    for (std::size_t two = 0; two < size; two += 3) {
      FakeMemory memory;
      save(memory, "kept");
      cut_save(memory, "lost", one, true);
      cut_save(memory, "lost", two, false);
      CHECK(load(memory) == "kept" || load(memory) == "lost");
      if (one < size / 2) CHECK(load(memory) == "kept");
    }
  }
}

TEST(a_first_save_cut_short_is_nothing_or_unreadable) {
  const std::size_t size = write_size("first");
  for (std::size_t bytes = 0; bytes < size; ++bytes) {
    FakeMemory memory;
    cut_save(memory, "first", bytes, true);
    CHECK(load(memory) == (bytes == 0 ? "(nothing)" : "(unreadable)"));
  }
}

TEST(sequence_numbers_may_wrap_around) {
  FakeMemory memory;
  memory.slots[0] = slot_with(0xFFFFFFFEU, record_of("start"));
  for (const char* name : {"last", "wrapped", "after", "later"}) {
    save(memory, name);
    CHECK(load(memory) == name);
  }
  memory.slots[0] = slot_with(0, record_of("new"));
  memory.slots[1] = slot_with(0xFFFFFFFFU, record_of("old"));
  CHECK(load(memory) == "new");
}

TEST(a_slot_never_written_is_nothing) {
  for (const std::uint8_t first : {0x00, 0xFF}) {
    for (const std::uint8_t second : {0x00, 0xFF}) {
      FakeMemory memory;
      memory.slots[0].assign(OMNI_SAVE_SLOT_BYTES, first);
      memory.slots[1].assign(OMNI_SAVE_SLOT_BYTES, second);
      CHECK(load(memory) == "(nothing)");
    }
  }
}

TEST(damaged_slots_are_unreadable_and_can_be_replaced) {
  FakeMemory memory;
  save(memory, "one");
  save(memory, "two");
  memory.slots[1][12] ^= 1U;
  CHECK(load(memory) == "one");
  memory.slots[0][12] ^= 1U;
  CHECK(load(memory) == "(unreadable)");
  save(memory, "fresh");
  CHECK(load(memory) == "fresh");

  FakeMemory garbage;
  garbage.slots[1][100] = 0;  // Anything but all erased or all zero.
  CHECK(load(garbage) == "(unreadable)");
  FakeMemory broken;
  broken.fail_reads = true;
  CHECK(load(broken) == "(unreadable)");
}

TEST(a_config_that_breaks_a_rule_is_not_loaded) {
  Bytes record = record_of("x");
  record[6] = 9;  // No such Effect.
  FakeMemory memory;
  memory.slots[0] = slot_with(7, record);
  CHECK(load(memory) == "(rejected)");
  // An older Config that still passes is the newest valid one.
  memory.slots[1] = slot_with(6, record_of("older"));
  CHECK(load(memory) == "older");
  // A save replaces the one that cannot be used, and is then the newest.
  cut_save(memory, "lost", 8, false);
  CHECK(load(memory) == "older");
  save(memory, "fresh");
  CHECK(load(memory) == "fresh");
}

TEST(a_failed_save_leaves_the_old_config_and_the_next_one_works) {
  FakeMemory memory;
  save(memory, "kept");
  Saves saves(memory);
  Config c = {};
  CHECK(saves.load(c) == Found::kConfig);
  memory.fail_writes = true;
  for (int i = 0; i < 2; ++i) {
    saves.start(named("failed"));
    CHECK(finish(saves) == SaveMemory::Progress::kFailed);
    CHECK(load(memory) == "kept");
  }
  memory.fail_writes = false;
  saves.start(named("good"));
  CHECK(finish(saves) == SaveMemory::Progress::kDone);
  CHECK(load(memory) == "good");
}
