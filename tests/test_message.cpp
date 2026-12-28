// Messages and Config records. The expected bytes are written out from
// docs/messages.md, with checksums computed by Python's zlib.
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "bytes.hpp"
#include "check.hpp"
#include "omni/message.hpp"

using omni::Config;
using omni::EffectType;
using omni::MessageReader;
using omni::MessageType;
using Event = omni::MessageReader::Event;

namespace {

const Bytes kUpload = {0xF5, 0x4F, 0x4D, 0xF6, 0x01, 0x01, 0x34, 0x12,
                       0x02, 0x00, '{',  '}',  0x2D, 0x30, 0x42, 0xC2};
const Bytes kStatusRequest = {0xF5, 0x4F, 0x4D, 0xF6, 0x01, 0x02, 0x34,
                              0x12, 0x00, 0x00, 0x8E, 0x39, 0xB5, 0x60};
// Name "A", one delay: time_ms 350, feedback 0.5, mix 0.25.
const Bytes kRecord = {0x01, 0x00, 0x01, 'A',  0x01, 0x02, 0x03, 0x00, 0x00, 0xAF,
                       0x43, 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x80, 0x3E};

struct Seen {
  Event event;
  std::uint16_t id;
  MessageType type;
  Bytes contents;
};

struct Feed {
  MessageReader reader;
  std::uint32_t now = 0;
  std::vector<Seen> seen;

  void note(Event event) {
    if (event == Event::kNone) return;
    const omni::Message& m = reader.message();
    Seen s{event, m.id, m.type, {}};
    if (m.contents) s.contents.assign(m.contents, m.contents + m.size);
    seen.push_back(s);
  }
  void push(const Bytes& bytes) {
    for (const std::uint8_t b : bytes) note(reader.push(b, now));
  }
  void wait(std::uint32_t ms) {
    now += ms;
    note(reader.check_stall(now));
  }
};

bool is_upload(const Seen& s) {
  return s.event == Event::kMessage && s.id == 0x1234 && s.type == MessageType::kUpload &&
         s.contents == Bytes{'{', '}'};
}

Config record_config() {
  Config c = {};
  CHECK(omni::read_record(kRecord.data(), kRecord.size(), c));
  return c;
}

bool accepted(const Bytes& record) {
  Config c = {};
  std::memset(c.name, 'z', 4);
  const bool ok = omni::read_record(record.data(), record.size(), c);
  if (!ok) CHECK(c.name[0] == 'z' && c.effect_count == 0);  // Untouched.
  return ok;
}

Bytes record_of(std::uint8_t type, const std::vector<float>& values) {
  Bytes r = {1, 0, 1, 'A', 1, type, static_cast<std::uint8_t>(values.size())};
  for (const float v : values) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, 4);
    for (unsigned i = 0; i < 4; ++i) r.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
  }
  return r;
}

}  // namespace

TEST(crc32_of_the_check_string) {
  const Bytes text = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  CHECK(omni::crc32(0, text.data(), text.size()) == 0xCBF43926U);
  CHECK(omni::crc32(omni::crc32(0, text.data(), 4), text.data() + 4, 5) == 0xCBF43926U);
}

TEST(golden_messages_to_omni) {
  Feed feed;
  feed.push(kUpload);
  CHECK(feed.seen.size() == 1 && is_upload(feed.seen[0]));
  feed.push(kStatusRequest);
  CHECK(feed.seen.size() == 2 && feed.seen[1].event == Event::kMessage);
  CHECK(feed.seen[1].type == MessageType::kStatusRequest && feed.seen[1].contents.empty());
}

TEST(golden_reply_from_omni) {
  const Bytes expected = Bytes{0xF5, 0x4F, 0x4D, 0xF6, 0x01, 0x81, 0x34, 0x12, 0x13, 0x00} +
                         kRecord + Bytes{0x97, 0xAD, 0x9C, 0x67};
  Bytes out(expected.size());
  CHECK(omni::write_message(MessageType::kSaved, 0x1234, kRecord.data(), kRecord.size(), out.data(),
                            out.size()) == expected.size());
  CHECK(out == expected);
  CHECK(omni::write_message(MessageType::kSaved, 0x1234, kRecord.data(), kRecord.size(), out.data(),
                            out.size() - 1) == 0);
}

TEST(noise_between_messages_is_ignored) {
  const Bytes noise = {0x00, 0xF6, 0x4D, 0x4F, '{', 0xF5, 0x4F, 0x00, 0xFF};
  Feed feed;
  feed.push(noise + kUpload + noise + kUpload + noise);
  CHECK(feed.seen.size() == 2 && is_upload(feed.seen[0]) && is_upload(feed.seen[1]));
}

TEST(repeated_and_partial_markers_still_match) {
  const Bytes rest(kUpload.begin() + 4, kUpload.end());
  for (const Bytes& start :
       {Bytes{0xF5, 0xF5, 0xF5, 0x4F, 0x4D, 0xF6}, Bytes{0xF5, 0x4F, 0xF5, 0x4F, 0x4D, 0xF6},
        Bytes{0xF5, 0x4F, 0x4D, 0xF5, 0x4F, 0x4D, 0xF6}}) {
    Feed feed;
    feed.push(start + rest);
    CHECK(feed.seen.size() == 1 && is_upload(feed.seen[0]));
  }
}

TEST(a_message_may_pause_anywhere_for_up_to_a_second) {
  for (std::size_t split = 0; split <= kUpload.size(); ++split) {
    Feed feed;
    feed.push(first(kUpload, split));
    feed.wait(1000);
    feed.push(after(kUpload, split));
    CHECK(feed.seen.size() == 1 && is_upload(feed.seen[0]));
  }
}

TEST(damage_to_any_byte_is_never_taken_for_the_message) {
  for (std::size_t at = 0; at < kUpload.size(); ++at) {
    for (const unsigned flip : {0x01U, 0x10U, 0x80U, 0xFFU}) {
      Bytes damaged = kUpload;
      damaged[at] = static_cast<std::uint8_t>(damaged[at] ^ flip);
      Feed feed;
      feed.push(damaged);
      feed.wait(1001);
      for (const Seen& s : feed.seen) {
        CHECK(s.event == Event::kBadChecksum || s.event == Event::kStalled ||
              s.event == Event::kTooLarge);
      }
      // Nothing is said about a message whose marker never appeared.
      CHECK(feed.seen.size() == (at < 4 ? 0U : 1U));
      feed.push(kUpload);
      CHECK(!feed.seen.empty() && is_upload(feed.seen.back()));
    }
  }
}

TEST(too_large_is_reported_at_the_end_of_the_header) {
  const Bytes header = {0xF5, 0x4F, 0x4D, 0xF6, 0x01, 0x01, 0x34, 0x12, 0x01, 0x10};
  Feed feed;
  feed.push(first(header, header.size() - 1));
  CHECK(feed.seen.empty());
  feed.push({header.back()});
  CHECK(feed.seen.size() == 1 && feed.seen[0].event == Event::kTooLarge);
  CHECK(feed.seen[0].id == 0x1234 && feed.seen[0].type == MessageType::kUpload);
  feed.push(Bytes(100, 'x') + kUpload);
  CHECK(feed.seen.size() == 2 && is_upload(feed.seen[1]));

  // 4096 bytes is still allowed.
  const Bytes body(4096, ' ');
  Bytes whole(4096 + 14);
  omni::write_message(MessageType::kUpload, 1, body.data(), body.size(), whole.data(),
                      whole.size());
  Feed full;
  full.push(whole);
  CHECK(full.seen.size() == 1 && full.seen[0].event == Event::kMessage);
  CHECK(full.seen[0].contents == body);
}

TEST(another_protocol_version_is_checked_then_reported) {
  const Bytes v2 = {0xF5, 0x4F, 0x4D, 0xF6, 0x02, 0x02, 0x07,
                    0x00, 0x00, 0x00, 0x71, 0x6B, 0x1D, 0x1B};
  Feed feed;
  feed.push(first(v2, v2.size() - 1));
  CHECK(feed.seen.empty());
  feed.push({v2.back()});
  CHECK(feed.seen.size() == 1 && feed.seen[0].event == Event::kUnsupported && feed.seen[0].id == 7);
  Bytes damaged = v2;
  damaged.back() = 0;
  feed.push(damaged + kUpload);
  CHECK(feed.seen.size() == 3 && feed.seen[1].event == Event::kBadChecksum);
  CHECK(is_upload(feed.seen.back()));
}

TEST(a_stall_is_noticed_and_the_next_message_is_received) {
  for (std::size_t sent = 4; sent < kUpload.size(); ++sent) {
    Feed feed;
    feed.push(first(kUpload, sent));
    feed.wait(1000);
    CHECK(feed.seen.empty());
    feed.wait(1);
    CHECK(feed.seen.size() == 1 && feed.seen[0].event == Event::kStalled);
    CHECK(feed.seen[0].id == (sent >= 8 ? 0x1234 : 0));
    feed.wait(5000);
    feed.push(kUpload);
    CHECK(feed.seen.size() == 2 && is_upload(feed.seen[1]));
  }
}

TEST(a_late_byte_reports_the_stall_and_starts_the_next_message) {
  Feed feed;
  feed.push(first(kUpload, 11));
  feed.now += 1001;
  feed.push(kUpload);  // No check_stall in between.
  CHECK(feed.seen.size() == 2 && feed.seen[0].event == Event::kStalled);
  CHECK(is_upload(feed.seen.back()));
}

TEST(a_stall_inside_the_marker_is_only_noise) {
  Feed feed;
  feed.push({0xF5, 0x4F});
  feed.wait(5000);
  feed.push(kUpload);
  CHECK(feed.seen.size() == 1 && is_upload(feed.seen[0]));
}

TEST(stalls_are_timed_across_the_clock_wrapping_around) {
  Feed feed;
  feed.now = 0xFFFFFF00U;
  feed.push(first(kUpload, 6));
  feed.wait(1000);  // Past zero.
  CHECK(feed.now < 1000 && feed.seen.empty());
  feed.push(after(kUpload, 6));
  CHECK(feed.seen.size() == 1 && is_upload(feed.seen[0]));

  feed.now = 0xFFFFFF00U;
  feed.push(first(kUpload, 6));
  feed.wait(1001);
  CHECK(feed.seen.size() == 2 && feed.seen[1].event == Event::kStalled);
}

TEST(record_bytes_are_those_of_the_docs) {
  const Config c = record_config();
  CHECK(std::strcmp(c.name, "A") == 0 && c.effect_count == 1);
  CHECK(c.layout == omni::LayoutId::kStandard && c.effects[0].type == EffectType::kDelay);
  CHECK(c.effects[0].values[0] == 350.0F && c.effects[0].values[1] == 0.5F &&
        c.effects[0].values[2] == 0.25F);
  Bytes out(kRecord.size());
  CHECK(omni::write_record(c, out.data(), out.size()) == kRecord.size() && out == kRecord);
  CHECK(omni::write_record(c, out.data(), out.size() - 1) == 0);
}

TEST(the_longest_record_round_trips) {
  Config c = {};
  std::memset(c.name, '~', 32);
  c.effect_count = 8;
  for (auto& e : c.effects) {
    e = {EffectType::kEq, {6.0F, 100.0F, -6.0F, 800.0F, 6.0F, 5000.0F, -0.0F}};
  }
  Bytes out(400);
  const std::size_t size = omni::write_record(c, out.data(), out.size());
  CHECK(size == 4 + 32 + 8 * (2 + 4 * 7));
  Config back = {};
  CHECK(omni::read_record(out.data(), size, back));
  Bytes again(400);
  CHECK(omni::write_record(back, again.data(), again.size()) == size && again == out);
}

TEST(every_truncation_and_any_extra_byte_is_refused) {
  for (std::size_t size = 0; size < kRecord.size(); ++size) {
    // Exactly sized, so that the sanitizer sees a read past the end.
    const Bytes cut = first(kRecord, size);
    CHECK(!accepted(cut));
  }
  CHECK(accepted(kRecord));
  CHECK(!accepted(kRecord + Bytes{0}));
}

TEST(record_fields_out_of_range_are_refused) {
  const auto with = [](std::size_t at, std::uint8_t value) {
    Bytes r = kRecord;
    r[at] = value;
    return accepted(r);
  };
  CHECK(!with(0, 2));     // Record version.
  CHECK(!with(1, 1));     // Layout.
  CHECK(!with(2, 0));     // Name length.
  CHECK(!with(3, 0x1F));  // Name characters.
  CHECK(!with(3, 0x7F));
  CHECK(!with(3, 0x80));
  CHECK(!with(3, 0x00));
  CHECK(with(3, 0x20) && with(3, 0x7E));
  CHECK(!with(4, 0));  // Effect count.
  CHECK(!with(4, 2));
  CHECK(!with(5, 3));  // Effect type.
  CHECK(!with(6, 2));  // Parameter count.
  CHECK(!with(6, 4));

  Bytes long_name = {1, 0, 33};
  long_name.insert(long_name.end(), 33, 'a');
  long_name.insert(long_name.end(), kRecord.begin() + 4, kRecord.end());
  CHECK(!accepted(long_name));

  Bytes nine = {1, 0, 1, 'A', 9};
  for (int i = 0; i < 9; ++i) nine.insert(nine.end(), kRecord.begin() + 5, kRecord.end());
  CHECK(!accepted(nine));
}

TEST(record_parameters_follow_the_ranges_of_the_design) {
  struct Range {
    std::uint8_t type;
    std::vector<float> good;
    std::size_t param;
    float min;
    float max;
  };
  const std::vector<float> drive = {0.5F, 0.5F, 0.0F};
  const std::vector<float> eq = {12.0F, 100.0F, 0.0F, 800.0F, 0.0F, 5000.0F, 0.0F};
  const std::vector<float> delay = {350.0F, 0.3F, 0.4F};
  const Range ranges[] = {
      {0, drive, 0, 0.0F, 1.0F},   {0, drive, 1, 0.0F, 1.0F},     {0, drive, 2, -24.0F, 12.0F},
      {1, eq, 0, 1.0F, 24.0F},     {1, eq, 1, 40.0F, 500.0F},     {1, eq, 2, -12.0F, 12.0F},
      {1, eq, 3, 200.0F, 4000.0F}, {1, eq, 4, -12.0F, 12.0F},     {1, eq, 5, 1500.0F, 10000.0F},
      {1, eq, 6, -12.0F, 12.0F},   {2, delay, 0, 20.0F, 2000.0F}, {2, delay, 1, 0.0F, 0.95F},
      {2, delay, 2, 0.0F, 1.0F},
  };
  const float inf = std::numeric_limits<float>::infinity();
  for (const Range& r : ranges) {
    const auto with = [&](float value) {
      std::vector<float> values = r.good;
      values[r.param] = value;
      return accepted(record_of(r.type, values));
    };
    CHECK(with(r.min) && with(r.max));
    CHECK(!with(std::nextafter(r.min, -inf)));
    CHECK(!with(std::nextafter(r.max, inf)));
    CHECK(!with(inf) && !with(-inf) && !with(std::numeric_limits<float>::quiet_NaN()));
  }
}

TEST(rejection_bytes) {
  const Bytes wire = {14, 0x02, 0x34, 0x01, 4, 't', 'o', 'n', 'e'};
  omni::Rejection r;
  r.reason = 14;
  r.effect = 2;
  r.offset = 0x0134;
  r.key = "tone";
  Bytes out(wire.size());
  CHECK(omni::write_rejection(r, out.data(), out.size()) == wire.size() && out == wire);
  CHECK(omni::write_rejection(r, out.data(), out.size() - 1) == 0);
  omni::Rejection back;
  CHECK(omni::read_rejection(wire.data(), wire.size(), back));
  CHECK(back.reason == 14 && back.effect == 2 && back.offset == 0x0134 && back.key == "tone");
  CHECK(omni::describe(back) == "a number is outside its range");

  const Bytes none = {65, 0xFF, 0, 0, 0};
  CHECK(omni::read_rejection(none.data(), none.size(), back));
  CHECK(back.effect == -1 && back.key.empty());
  CHECK(omni::describe(back) == "needs more processor than is allowed");

  for (std::size_t size = 0; size < wire.size(); ++size) {
    const Bytes cut = first(wire, size);
    CHECK(!omni::read_rejection(cut.data(), cut.size(), back));
  }
  for (const std::uint8_t reason : {0, 15, 64, 68, 79, 81}) {
    const Bytes bad = {reason, 0xFF, 0, 0, 0};
    CHECK(!omni::read_rejection(bad.data(), bad.size(), back));
  }
  const Bytes ninth = {14, 8, 0, 0, 0};
  CHECK(!omni::read_rejection(ninth.data(), ninth.size(), back));
}

TEST(status_bytes) {
  omni::Status s;
  s.why_none = omni::NoConfig::kNeverSaved;
  s.nine_volts = true;
  Bytes out(2);
  CHECK(omni::write_status(s, out.data(), out.size()) == 2 && (out == Bytes{0x08, 0x01}));
  CHECK(omni::write_status(s, out.data(), 1) == 0);

  const Bytes wire = Bytes{0x07, 0x00} + kRecord;
  s = {};
  s.why_none = omni::NoConfig::kActive;
  s.saved = true;
  s.engaged = true;
  s.config = record_config();
  out.assign(wire.size(), 0);
  CHECK(omni::write_status(s, out.data(), out.size()) == wire.size() && out == wire);
  CHECK(omni::write_status(s, out.data(), out.size() - 1) == 0);

  omni::Status back;
  CHECK(omni::read_status(wire.data(), wire.size(), back));
  CHECK(back.why_none == omni::NoConfig::kActive && back.saved && back.engaged);
  CHECK(!back.nine_volts && std::strcmp(back.config.name, "A") == 0);

  for (std::size_t size = 0; size < wire.size(); ++size) {
    const Bytes cut = first(wire, size);
    CHECK(!omni::read_status(cut.data(), cut.size(), back));
  }
  for (const Bytes& bad : {Bytes{0x10, 1}, Bytes{0x00, 5}, Bytes{0x01, 1}, Bytes{0x00, 0},
                           Bytes{0x02, 1}, Bytes{0x00, 1, 0}, Bytes{0x00, 0} + kRecord}) {
    CHECK(!omni::read_status(bad.data(), bad.size(), back));
  }
}
