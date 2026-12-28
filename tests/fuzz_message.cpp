// Fuzzes MessageReader, Control with a real Engine, and the functions that read
// records, rejections and status. Works with libFuzzer (-DOMNI_LIBFUZZER) or on
// its own:
//   fuzz_message [iterations] [seed]
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bytes.hpp"
#include "fakes.hpp"
#include "json.hpp"
#include "omni/control.hpp"
#include "valid.hpp"

namespace {

using omni::MessageType;
using Event = omni::MessageReader::Event;

// How often each outcome was reached, to show that the inputs get everywhere.
std::uint64_t g_replies[8];
std::uint64_t g_reasons[256];
std::uint64_t g_read[3];
std::uint64_t g_stalls;

struct Random {
  std::uint64_t state;
  std::size_t below(std::size_t bound) {
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return bound != 0 ? static_cast<std::size_t>(state % bound) : 0;
  }
  std::uint8_t byte() { return static_cast<std::uint8_t>(below(256)); }
};

// An input starts with this: odd for a stream over two Links, followed by the
// length of the first Link's part.
constexpr std::size_t kStreamHeader = 3;

// A Link that hands Control its stream a piece at a time. A second reader sees
// exactly the bytes and times that Control sees, and notes what calls for a reply.
struct FuzzLink final : omni::Link {
  Bytes stream;
  std::size_t at = 0;
  std::size_t arrived = 0;
  std::size_t accept = SIZE_MAX;
  Bytes out;
  omni::MessageReader shadow;
  std::vector<std::uint16_t> owed;
  const std::uint32_t* now = nullptr;

  void note(Event event) {
    const omni::Message& m = shadow.message();
    switch (event) {
      case Event::kNone: return;
      case Event::kStalled: ++g_stalls; break;
      case Event::kBadChecksum: break;
      case Event::kMessage:
      case Event::kTooLarge:
      case Event::kUnsupported:
        if (static_cast<unsigned>(m.type) >= 0x81U) return;
        break;
    }
    owed.push_back(m.id);
  }
  std::size_t read(std::uint8_t* to, std::size_t capacity) override {
    if (at == arrived || capacity == 0) return 0;
    *to = stream[at++];
    note(shadow.push(*to, *now));
    return 1;
  }
  std::size_t write(const std::uint8_t* from, std::size_t size) override {
    const std::size_t count = std::min(size, accept);
    out.insert(out.end(), from, from + count);
    return count;
  }
};

// Every reply is whole, of a kind that Omni sends, and readable. Returns their IDs.
std::vector<std::uint16_t> require_replies(const Bytes& out) {
  omni::MessageReader reader;
  std::vector<std::uint16_t> ids;
  std::size_t used = 0;
  for (const std::uint8_t byte : out) {
    const Event event = reader.push(byte, 0);
    if (event == Event::kNone) continue;
    REQUIRE(event == Event::kMessage);
    const omni::Message& m = reader.message();
    ids.push_back(m.id);
    used += m.size + OMNI_MESSAGE_OVERHEAD_BYTES;
    const auto type = static_cast<unsigned>(m.type);
    REQUIRE(type >= 0x81U && type <= 0x86U);
    ++g_replies[type - 0x81U];
    if (m.type == MessageType::kSaved || m.type == MessageType::kNotSaved) {
      omni::Config config = {};
      REQUIRE(omni::read_record(m.contents, m.size, config));
      require_valid(config);
    } else if (m.type == MessageType::kRejected) {
      omni::Rejection rejection;
      REQUIRE(omni::read_rejection(m.contents, m.size, rejection));
      ++g_reasons[rejection.reason];
    } else if (m.type == MessageType::kDamaged) {
      REQUIRE(m.size == 1 && (m.contents[0] == 1 || m.contents[0] == 2));
    } else if (m.type == MessageType::kBusy) {
      REQUIRE(m.size == 0);
    } else {
      omni::Status status;
      REQUIRE(omni::read_status(m.contents, m.size, status));
      if (status.why_none == omni::NoConfig::kActive) require_valid(status.config);
    }
  }
  REQUIRE(used == out.size());  // Nothing between or after the replies.
  return ids;
}

void run_control(const std::uint8_t* data, std::size_t size) {
  // Dear drives and little memory, so that both Fit rejections are reached.
  static const omni::PlatformCosts costs = {{0.09F, 0.01F, 0.01F}, 0.02F, 0.4F};
  static std::vector<float> delay(2 * 2 * 96000);
  Random random{omni::crc32(0, data, size) * 0x9E3779B97F4A7C15ULL + 1};

  std::uint32_t now = random.below(4) == 0 ? 0xFFFFFF00U : 0;
  FuzzLink links[2];
  const std::size_t body = size - kStreamHeader;
  const std::size_t split =
      std::min<std::size_t>(data[1] | (static_cast<std::size_t>(data[2]) << 8U), body);
  links[0].stream.assign(data + kStreamHeader, data + kStreamHeader + split);
  links[1].stream.assign(data + kStreamHeader + split, data + size);
  for (FuzzLink& link : links) link.now = &now;

  FakeMemory memory;
  memory.step = 1 + random.below(64);
  memory.fail_writes = random.below(4) == 0;
  if (random.below(8) == 0) {  // Something odd left in a slot.
    Bytes& slot = memory.slots[random.below(2)];
    for (std::size_t i = random.below(40); i > 0; --i) slot[random.below(64)] = random.byte();
  }

  omni::Engine engine({delay.data(), delay.size()}, costs);
  omni::Link* ports[2] = {&links[0], &links[1]};
  omni::Control control(engine, memory, ports, 2);
  control.start(random.below(16) == 0);
  const omni::Panel panel = {random.below(2) == 0, random.below(2) == 0};

  const auto turn = [&] {
    if (engine.changing()) {
      float block[OMNI_MAX_BLOCK_FRAMES] = {};
      engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
    }
    control.poll(now, panel);
    for (FuzzLink& link : links) link.note(link.shadow.check_stall(now));
  };

  while (links[0].arrived < links[0].stream.size() || links[1].arrived < links[1].stream.size()) {
    for (FuzzLink& link : links) {
      const std::size_t more = random.below(4) == 0 ? random.below(8) : random.below(400);
      link.arrived = std::min(link.stream.size(), link.arrived + more);
      const std::size_t accepts[] = {0, 1, 13, SIZE_MAX, SIZE_MAX, SIZE_MAX};
      link.accept = accepts[random.below(6)];
    }
    turn();
    now += random.below(32) == 0 ? static_cast<std::uint32_t>(900 + random.below(300)) : 1;
  }
  // Let everything finish: what is left to read, stalls, changes and saves.
  for (FuzzLink& link : links) link.accept = SIZE_MAX;
  for (int i = 0; i < OMNI_SAVE_SLOT_BYTES + 64; ++i) {
    now += i == 8 ? 2000 : 1;
    turn();
  }

  for (FuzzLink& link : links) {
    REQUIRE(link.at == link.stream.size());
    std::vector<std::uint16_t> ids = require_replies(link.out);
    // Exactly one reply to each message or damage that calls for one.
    std::sort(ids.begin(), ids.end());
    std::sort(link.owed.begin(), link.owed.end());
    REQUIRE(ids == link.owed);
  }
}

// Whatever is accepted obeys the rules, and writes back as the same bytes.
void run_readers(const std::uint8_t* data, std::size_t size) {
  // Exactly sized, so that AddressSanitizer sees a read one byte past the end.
  const Bytes in(data, data + size);
  std::uint8_t out[OMNI_CONFIG_MAX_BYTES];
  const auto same = [&](std::size_t written) {
    REQUIRE(written == in.size() && std::memcmp(out, in.data(), written) == 0);
  };

  omni::Config config = {};
  if (omni::read_record(in.data(), in.size(), config)) {
    ++g_read[0];
    require_valid(config);
    same(omni::write_record(config, out, sizeof out));
  }
  omni::Rejection rejection;
  if (omni::read_rejection(in.data(), in.size(), rejection)) {
    ++g_read[1];
    same(omni::write_rejection(rejection, out, sizeof out));
  }
  omni::Status status;
  if (omni::read_status(in.data(), in.size(), status)) {
    ++g_read[2];
    if (status.why_none == omni::NoConfig::kActive) require_valid(status.config);
    same(omni::write_status(status, out, sizeof out));
  }
}

}  // namespace

// libFuzzer looks for this name.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size == 0) return 0;
  if ((data[0] & 1U) == 0) {
    run_readers(data + 1, size - 1);
  } else if (size >= kStreamHeader) {
    run_control(data, size);
  }
  return 0;
}

#ifndef OMNI_LIBFUZZER
namespace {

Bytes framed(MessageType type, std::uint16_t id, const Bytes& contents) {
  Bytes out(contents.size() + OMNI_MESSAGE_OVERHEAD_BYTES);
  omni::write_message(type, id, contents.data(), contents.size(), out.data(), out.size());
  return out;
}

void mutate(Bytes& bytes, Random& random) {
  const std::size_t at = random.below(bytes.size() + 1);
  const auto where = bytes.begin() + static_cast<std::ptrdiff_t>(at);
  const std::size_t length = std::min(1 + random.below(12), bytes.size() - at);
  const std::uint8_t special[] = {0x00, 0x01, 0xF5, 0x4F, 0xF6, 0xFF, 0x7F, '"', '}', '9'};
  switch (random.below(6)) {
    case 0:
      if (at < bytes.size()) bytes[at] ^= static_cast<std::uint8_t>(1U << random.below(8));
      break;
    case 1: bytes.insert(where, special[random.below(sizeof special)]); break;
    case 2: bytes.erase(where, where + static_cast<std::ptrdiff_t>(length)); break;
    case 3: bytes.resize(at); break;
    case 4: {
      const Bytes piece(where, where + static_cast<std::ptrdiff_t>(length));
      bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(random.below(bytes.size() + 1)),
                   piece.begin(), piece.end());
      break;
    }
    default:
      if (at < bytes.size()) bytes[at] = random.byte();
  }
}

Bytes config_text(Random& random) {
  static const char* const effects[] = {kDriveJson, kEqJson, kDelayJson};
  std::string list = effects[random.below(3)];
  // Now and then more than fits, or more than there may be.
  for (std::size_t n = random.below(8) == 0 ? random.below(9) : random.below(2); n > 0; --n) {
    list += std::string(",") + effects[random.below(3)];
  }
  if (random.below(16) == 0) {
    list = R"({"type":"delay","time_ms":2000,"feedback":0,"mix":0})";
    list += "," + list + "," + list;
  }
  const std::string text = config_json(list, "fuzz");
  return {text.begin(), text.end()};
}

// One message, or one thing that is nearly one.
Bytes piece(Random& random) {
  const auto id = static_cast<std::uint16_t>(random.below(5));
  switch (random.below(12)) {
    case 0: return framed(MessageType::kStatusRequest, id, {});
    case 1: {  // Any type, including those that only Omni sends.
      Bytes out = framed(MessageType::kStatusRequest, id, {});
      out[5] = random.byte();
      const std::uint32_t crc = omni::crc32(0, out.data() + 4, 6);
      for (unsigned i = 0; i < 4; ++i) out[10 + i] = static_cast<std::uint8_t>(crc >> (8U * i));
      return out;
    }
    case 2: {  // Another protocol version.
      Bytes out = framed(MessageType::kUpload, id, {'{', '}'});
      out[4] = 2;
      const std::uint32_t crc = omni::crc32(0, out.data() + 4, 8);
      for (unsigned i = 0; i < 4; ++i) out[12 + i] = static_cast<std::uint8_t>(crc >> (8U * i));
      return out;
    }
    case 3: {  // A length that no Config may have.
      Bytes out = {0xF5, 0x4F, 0x4D, 0xF6, 1, 1, static_cast<std::uint8_t>(id), 0, 0, 0x20};
      return out;
    }
    case 4: {  // Noise.
      Bytes out(random.below(40));
      for (std::uint8_t& b : out) b = random.byte();
      return out;
    }
    default: {
      Bytes text = config_text(random);
      // Faults inside a message that arrives whole, to reach the parser.
      if (random.below(3) == 0) {
        for (std::size_t n = 1 + random.below(3); n > 0; --n) mutate(text, random);
      }
      return framed(MessageType::kUpload, id, text);
    }
  }
}

// A record, rejection or status, mostly broken.
Bytes body(Random& random) {
  Bytes out(OMNI_REPLY_MAX_BYTES);
  omni::Status status;
  const Bytes text = config_text(random);
  omni::parse_config({reinterpret_cast<const char*>(text.data()), text.size()}, status.config);
  status.why_none = omni::NoConfig::kActive;
  status.saved = random.below(2) == 0;
  switch (random.below(3)) {
    case 0: out.resize(omni::write_record(status.config, out.data(), out.size())); break;
    case 1:
      if (random.below(3) == 0) status.why_none = static_cast<omni::NoConfig>(random.below(5));
      out.resize(omni::write_status(status, out.data(), out.size()));
      break;
    default: out = {static_cast<std::uint8_t>(1 + random.below(14)), 0xFF, 2, 0, 3, 'm', 'i', 'x'};
  }
  for (std::size_t n = random.below(3); n > 0; --n) mutate(out, random);
  return out;
}

Bytes generate(Random& random) {
  if (random.below(4) == 0) return Bytes{0} + body(random);
  Bytes parts[2];
  for (Bytes& part : parts) {
    for (std::size_t n = random.below(4); n > 0; --n) {
      part = part + piece(random);
      // Cut some short, so that they stall or swallow what follows.
      if (random.below(16) == 0) part.resize(part.size() - random.below(part.size() + 1));
    }
    if (random.below(3) == 0) mutate(part, random);
  }
  const std::size_t split = parts[0].size();
  return Bytes{1, static_cast<std::uint8_t>(split), static_cast<std::uint8_t>(split >> 8U)} +
         parts[0] + parts[1];
}

void print_counts(const char* title, const char* const* names, const std::uint64_t* counts,
                  std::size_t size) {
  std::printf("%s:\n", title);
  for (std::size_t i = 0; i < size; ++i) {
    std::printf("  %10llu  %s\n", static_cast<unsigned long long>(counts[i]), names[i]);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const unsigned long long iterations = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 100000;
  const unsigned long long seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
  Random random{seed * 0x9E3779B97F4A7C15ULL + 1};
  for (unsigned long long i = 0; i < iterations; ++i) {
    const Bytes input = generate(random);
    LLVMFuzzerTestOneInput(input.data(), input.size());
    if ((i + 1) % 500000 == 0) {
      std::printf("%llu inputs\n", i + 1);
      std::fflush(stdout);
    }
  }
  std::printf("fuzz: %llu message inputs, seed %llu, no failures\n", iterations, seed);
  const char* const replies[] = {"Saved", "Not saved", "Rejected", "Damaged", "Busy", "Status"};
  print_counts("replies", replies, g_replies, 6);
  std::printf("  of which stalls: %llu\nrejections by reason:\n",
              static_cast<unsigned long long>(g_stalls));
  for (int reason = 0; reason < 256; ++reason) {
    if (g_reasons[reason] == 0) continue;
    omni::Rejection rejection;
    rejection.reason = static_cast<std::uint8_t>(reason);
    const std::string_view name = omni::describe(rejection);
    std::printf("  %10llu  %d %.*s\n", static_cast<unsigned long long>(g_reasons[reason]), reason,
                static_cast<int>(name.size()), name.data());
  }
  const char* const read[] = {"records", "rejections", "status"};
  print_counts("accepted by the read functions", read, g_read, 3);
}
#endif
