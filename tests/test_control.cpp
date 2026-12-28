// Control with a real Engine. Replies are checked against docs/messages.md.
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "fakes.hpp"
#include "json.hpp"
#include "omni/control.hpp"

using omni::MessageType;
using omni::NoConfig;

namespace {

const omni::PlatformCosts kFree = {{0.0F, 0.0F, 0.0F}, 0.0F, 1.0F};
constexpr std::size_t kMemoryFrames = 2 * OMNI_CONFIG_MAX_EFFECTS * 96000;

const char* const kEcho = R"({"type":"delay","time_ms":350,"feedback":0.5,"mix":0.25})";
// Name "A", one delay: time_ms 350, feedback 0.5, mix 0.25.
const Bytes kEchoRecord = {0x01, 0x00, 0x01, 'A',  0x01, 0x02, 0x03, 0x00, 0x00, 0xAF,
                           0x43, 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x80, 0x3E};

struct Reply {
  MessageType type;
  std::uint16_t id;
  Bytes contents;
};

Bytes message(MessageType type, std::uint16_t id, const std::string& text = "") {
  Bytes out(text.size() + 14);
  const Bytes body(text.begin(), text.end());
  CHECK(omni::write_message(type, id, body.data(), body.size(), out.data(), out.size()) ==
        out.size());
  return out;
}
Bytes upload(std::uint16_t id, const std::string& effects = kEcho, const std::string& name = "A") {
  return message(MessageType::kUpload, id, config_json(effects, name));
}
Bytes ask(std::uint16_t id) { return message(MessageType::kStatusRequest, id); }

struct Pedal {
  std::vector<float> delay;
  FakeMemory& memory;
  FakeLink usb;
  FakeLink radio;
  omni::Engine engine;
  omni::Link* links[2] = {&usb, &radio};
  omni::Control control;
  std::uint32_t now = 0;
  omni::Panel panel = {false, true};

  explicit Pedal(FakeMemory& save, bool skip_saved = false,
                 const omni::PlatformCosts& costs = kFree, std::size_t frames = kMemoryFrames)
      : delay(frames),
        memory(save),
        engine({delay.data(), delay.size()}, costs),
        control(engine, memory, links, 2) {
    control.start(skip_saved);
    run(40);  // Past the first crossfade.
  }

  // One millisecond of the pedal: an audio block and a turn of the main loop.
  void tick() {
    float block[OMNI_MAX_BLOCK_FRAMES] = {};
    engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
    control.poll(++now, panel);
  }
  void run(int milliseconds) {
    for (int i = 0; i < milliseconds; ++i) tick();
  }

  static std::vector<Reply> replies(FakeLink& link) {
    omni::MessageReader reader;
    std::vector<Reply> found;
    std::size_t used = 0;
    for (const std::uint8_t byte : link.out) {
      if (reader.push(byte, 0) == omni::MessageReader::Event::kNone) continue;
      const omni::Message& m = reader.message();
      found.push_back({m.type, m.id, Bytes(m.contents, m.contents + m.size)});
      used += m.size + 14;
    }
    CHECK(used == link.out.size());  // Nothing but whole messages.
    link.out.clear();
    return found;
  }

  [[nodiscard]] omni::Status status() const { return control.status(panel); }
  std::vector<float> play(int blocks) {
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
      float block[OMNI_MAX_BLOCK_FRAMES];
      for (int n = 0; n < OMNI_MAX_BLOCK_FRAMES; ++n) {
        block[n] = 0.05F * std::sin(0.05F * static_cast<float>(b * OMNI_MAX_BLOCK_FRAMES + n));
      }
      engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
      control.poll(++now, panel);
      out.insert(out.end(), block, block + OMNI_MAX_BLOCK_FRAMES);
    }
    return out;
  }
};

bool is(const std::vector<Reply>& replies, MessageType type, std::uint16_t id,
        const Bytes& contents) {
  return replies.size() == 1 && replies[0].type == type && replies[0].id == id &&
         replies[0].contents == contents;
}

bool rejected(const std::vector<Reply>& replies, std::uint16_t id, std::uint8_t reason) {
  return replies.size() == 1 && replies[0].type == MessageType::kRejected && replies[0].id == id &&
         replies[0].contents.size() >= 5 && replies[0].contents[0] == reason;
}

}  // namespace

TEST(an_upload_is_applied_saved_and_reported) {
  FakeMemory memory;
  Pedal pedal(memory);
  CHECK(pedal.status().why_none == NoConfig::kNeverSaved);
  pedal.usb.send(upload(0x1234));
  pedal.run(100);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kSaved, 0x1234, kEchoRecord));
  CHECK(pedal.radio.out.empty());
  CHECK(memory.writes == 1);

  pedal.panel = {true, true};
  pedal.radio.send(ask(9));
  pedal.run(2);
  // Active, saved, Engaged and with 9 V.
  CHECK(is(Pedal::replies(pedal.radio), MessageType::kStatus, 9, Bytes{0x0F, 0x00} + kEchoRecord));
  CHECK(pedal.usb.out.empty());

  Pedal restarted(memory);
  restarted.usb.send(ask(1));
  restarted.run(2);
  CHECK(
      is(Pedal::replies(restarted.usb), MessageType::kStatus, 1, Bytes{0x0B, 0x00} + kEchoRecord));
}

TEST(a_reply_waits_until_the_change_and_the_save_are_done) {
  FakeMemory memory;
  memory.step = 1;
  Pedal pedal(memory);
  pedal.usb.send(upload(1));
  pedal.run(5);
  CHECK(pedal.usb.out.empty() && memory.writes == 0);  // Still crossfading.
  CHECK(pedal.status().why_none == NoConfig::kActive && !pedal.status().saved);
  pedal.run(20);
  CHECK(pedal.usb.out.empty() && memory.writes == 1);  // Saving a byte at a time.
  CHECK(!pedal.status().saved);
  pedal.run(200);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kSaved, 1, kEchoRecord));
  CHECK(pedal.status().saved);
}

TEST(a_second_upload_is_answered_busy_on_either_link) {
  FakeMemory memory;
  memory.step = 1;
  Pedal pedal(memory);
  pedal.usb.send(upload(1));
  pedal.run(2);
  pedal.radio.send(upload(2, kDelayJson, "B"));
  pedal.run(2);
  CHECK(is(Pedal::replies(pedal.radio), MessageType::kBusy, 2, {}));
  pedal.run(30);  // Now saving.
  CHECK(memory.writes == 1);
  pedal.usb.send(upload(3, kDelayJson, "B"));
  pedal.radio.send(ask(4));
  pedal.run(2);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kBusy, 3, {}));
  CHECK(is(Pedal::replies(pedal.radio), MessageType::kStatus, 4, Bytes{0x09, 0x00} + kEchoRecord));
  pedal.run(200);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kSaved, 1, kEchoRecord));
  CHECK(pedal.radio.out.empty() && memory.writes == 1);
}

TEST(each_stage_of_the_checks_rejects_with_its_reason) {
  FakeMemory memory;
  {
    Pedal pedal(memory);
    const std::string text = config_json(R"({"type":"delay","time_ms":350,"feedback":2,"mix":0})");
    pedal.usb.send(message(MessageType::kUpload, 1, text));
    pedal.run(2);
    const std::size_t at = text.find("2,");
    // Out of range, the first Effect, where the number starts, and its key.
    CHECK(is(
        Pedal::replies(pedal.usb), MessageType::kRejected, 1,
        Bytes{14, 0, static_cast<std::uint8_t>(at), 0, 8, 'f', 'e', 'e', 'd', 'b', 'a', 'c', 'k'}));
    pedal.usb.send(message(MessageType::kUpload, 2, "{"));
    pedal.run(2);
    CHECK(is(Pedal::replies(pedal.usb), MessageType::kRejected, 2, {2, 0xFF, 1, 0, 0}));

    const Bytes long_header = {0xF5, 0x4F, 0x4D, 0xF6, 1, 1, 3, 0, 0x01, 0x10};
    pedal.usb.send(long_header + Bytes(4097 + 4, ' '));
    pedal.run(40);
    CHECK(is(Pedal::replies(pedal.usb), MessageType::kRejected, 3, {1, 0xFF, 0, 0, 0}));

    const Bytes version2 = {0xF5, 0x4F, 0x4D, 0xF6, 0x02, 0x02, 0x07,
                            0x00, 0x00, 0x00, 0x71, 0x6B, 0x1D, 0x1B};
    pedal.usb.send(version2);
    pedal.run(2);
    CHECK(is(Pedal::replies(pedal.usb), MessageType::kRejected, 7, {80, 0xFF, 0, 0, 0}));
    // Type 03, which there is no such thing as.
    Bytes unknown = message(MessageType::kStatusRequest, 8);
    unknown[5] = 0x03;
    const std::uint32_t crc = omni::crc32(0, unknown.data() + 4, 6);
    for (unsigned i = 0; i < 4; ++i) unknown[10 + i] = static_cast<std::uint8_t>(crc >> (8U * i));
    pedal.usb.send(unknown);
    pedal.run(2);
    CHECK(rejected(Pedal::replies(pedal.usb), 8, 80));
    CHECK(pedal.status().why_none == NoConfig::kNeverSaved && memory.writes == 0);
  }
  {
    const omni::PlatformCosts dear = {{0.0F, 0.0F, 0.5F}, 0.0F, 0.4F};
    Pedal pedal(memory, false, dear);
    pedal.usb.send(upload(1));
    pedal.run(2);
    CHECK(is(Pedal::replies(pedal.usb), MessageType::kRejected, 1, {65, 0xFF, 0, 0, 0}));
  }
  {
    Pedal pedal(memory, false, kFree, 100);
    pedal.usb.send(upload(1));
    pedal.run(2);
    CHECK(is(Pedal::replies(pedal.usb), MessageType::kRejected, 1, {66, 0xFF, 0, 0, 0}));
    CHECK(memory.writes == 0);
  }
}

TEST(damaged_and_stalled_messages_are_reported) {
  FakeMemory memory;
  Pedal pedal(memory);
  Bytes wrong = upload(5);
  wrong.back() ^= 1U;
  pedal.usb.send(wrong);
  pedal.run(5);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kDamaged, 5, {1}));

  // The cable comes out partway.
  pedal.usb.send(first(upload(6), 30));
  pedal.run(1000);
  CHECK(pedal.usb.out.empty());
  pedal.run(5);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kDamaged, 6, {2}));
  pedal.usb.send(upload(7));
  pedal.run(100);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kSaved, 7, kEchoRecord));
}

TEST(omnis_own_kinds_of_message_are_not_answered) {
  FakeMemory memory;
  Pedal pedal(memory);
  for (int type = 0x81; type <= 0x86; ++type) {
    pedal.usb.send(message(static_cast<MessageType>(type), 1, "x"));
  }
  pedal.run(5);
  CHECK(pedal.usb.out.empty() && pedal.usb.in.empty());
}

TEST(a_failed_save_is_reported_and_the_new_config_keeps_playing) {
  FakeMemory memory;
  memory.fail_writes = true;
  Pedal pedal(memory);
  pedal.usb.send(upload(1));
  pedal.run(100);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kNotSaved, 1, kEchoRecord));
  CHECK(pedal.status().why_none == NoConfig::kActive && !pedal.status().saved);
  CHECK(std::strcmp(pedal.status().config.name, "A") == 0);
}

TEST(a_link_may_take_a_reply_one_byte_at_a_time) {
  FakeMemory memory;
  Pedal pedal(memory);
  pedal.usb.accept = 1;
  pedal.usb.send(ask(1) + ask(2));
  pedal.run(3);
  CHECK(pedal.usb.out.size() == 3);
  CHECK(pedal.usb.in.size() == 14);  // The second waits for the first reply to be out.
  pedal.run(100);
  const std::vector<Reply> both = Pedal::replies(pedal.usb);
  CHECK(both.size() == 2 && both[0].id == 1 && both[1].id == 2);
}

TEST(an_upload_result_follows_a_reply_that_is_still_going_out) {
  FakeMemory memory;
  Pedal pedal(memory);
  pedal.usb.send(upload(1));
  pedal.run(2);
  pedal.usb.accept = 0;  // Nobody is reading.
  pedal.usb.send(ask(2));
  pedal.run(100);
  CHECK(pedal.usb.out.empty() && pedal.status().saved);
  // The other Link is not held up.
  pedal.radio.send(upload(3, kDelayJson, "B"));
  pedal.run(100);
  CHECK(Pedal::replies(pedal.radio).size() == 1);
  pedal.usb.accept = 3;
  pedal.run(100);
  const std::vector<Reply> both = Pedal::replies(pedal.usb);
  CHECK(both.size() == 2 && both[0].type == MessageType::kStatus && both[0].id == 2);
  CHECK(both.size() == 2 && both[1].type == MessageType::kSaved && both[1].id == 1 &&
        both[1].contents == kEchoRecord);
}

TEST(a_reply_that_is_stuck_does_not_stall_a_message_already_arriving) {
  FakeMemory memory;
  Pedal pedal(memory);
  pedal.usb.accept = 0;  // Nobody is reading.
  pedal.usb.send(upload(1));
  pedal.run(2);
  pedal.usb.send(first(ask(2), 8));
  pedal.run(100);  // The Upload's result is now waiting to go out.
  pedal.usb.send(after(ask(2), 8));
  pedal.run(2000);
  pedal.usb.accept = SIZE_MAX;
  pedal.run(5);
  const std::vector<Reply> both = Pedal::replies(pedal.usb);
  CHECK(both.size() == 2 && both[0].type == MessageType::kSaved && both[0].id == 1);
  CHECK(both.size() == 2 && both[1].type == MessageType::kStatus && both[1].id == 2);
}

TEST(a_rejected_or_damaged_upload_does_not_change_the_sound) {
  FakeMemory memory_a;
  FakeMemory memory_b;
  Pedal touched(memory_a);
  Pedal alone(memory_b);
  for (Pedal* pedal : {&touched, &alone}) {
    pedal->usb.send(upload(1));
    pedal->run(100);
  }
  Bytes wrong = upload(3);
  wrong.back() ^= 1U;
  const Bytes bad[] = {upload(2, "{\"type\":\"fuzz\"}"), wrong, first(upload(4), 20)};
  for (const Bytes& bytes : bad) {
    touched.usb.send(bytes);
    CHECK(touched.play(1100) == alone.play(1100));
  }
  CHECK(Pedal::replies(touched.usb).size() == 4);
}

TEST(a_saved_config_that_no_longer_fits_is_not_applied) {
  FakeMemory memory;
  {
    Pedal pedal(memory);
    pedal.usb.send(upload(1));
    pedal.run(100);
  }
  const omni::PlatformCosts dear = {{0.0F, 0.0F, 0.5F}, 0.0F, 0.4F};
  Pedal pedal(memory, false, dear);
  CHECK(pedal.status().why_none == NoConfig::kRejected && !pedal.status().saved);
  pedal.usb.send(ask(1));
  pedal.run(2);
  CHECK(is(Pedal::replies(pedal.usb), MessageType::kStatus, 1, {0x08, 3}));
}

TEST(a_skipped_config_is_kept_until_a_new_one_is_saved) {
  FakeMemory memory;
  {
    Pedal pedal(memory);
    pedal.usb.send(upload(1));
    pedal.run(100);
  }
  const Bytes first_slot = memory.slots[0];
  Pedal pedal(memory, true);
  CHECK(pedal.status().why_none == NoConfig::kSkipped && !pedal.status().saved);
  pedal.usb.send(upload(2, kEcho, "B"));
  pedal.run(100);
  CHECK(Pedal::replies(pedal.usb).size() == 1);
  CHECK(memory.slots[0] == first_slot);
  const Pedal restarted(memory);
  CHECK(std::strcmp(restarted.status().config.name, "B") == 0);
}

TEST(power_up_says_why_there_is_no_config) {
  FakeMemory blank;
  CHECK(Pedal(blank).status().why_none == NoConfig::kNeverSaved);
  CHECK(Pedal(blank, true).status().why_none == NoConfig::kNeverSaved);
  FakeMemory garbage;
  garbage.slots[0][5] = 1;
  CHECK(Pedal(garbage).status().why_none == NoConfig::kUnreadable);
}

TEST(an_upload_just_after_power_up_waits_for_nothing_and_says_busy) {
  FakeMemory memory;
  {
    Pedal pedal(memory);
    pedal.usb.send(upload(1));
    pedal.run(100);
  }
  std::vector<float> delay(kMemoryFrames);
  omni::Engine engine({delay.data(), delay.size()}, kFree);
  FakeLink usb;
  omni::Link* links[1] = {&usb};
  omni::Control control(engine, memory, links, 1);
  control.start(false);
  usb.send(upload(2));
  control.poll(1, {false, true});  // No audio block yet, so still crossfading.
  CHECK(is(Pedal::replies(usb), MessageType::kBusy, 2, {}));
}
