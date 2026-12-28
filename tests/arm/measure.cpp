// Measures memory on the emulated chip: the size of each main object, and the
// deepest stack that each entry point of the core uses.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "omni/control.hpp"

namespace {

constexpr std::uint32_t kPaint = 0xA5A5A5A5;
constexpr std::size_t kPaintedWords = 16 * 1024;

const omni::PlatformCosts kFree = {{0.0F, 0.0F, 0.0F}, 0.0F, 1.0F};
const char kConfig[] =
    R"({"version":1,"name":"Crunchy echo","layout":"standard","effects":[)"
    R"({"type":"drive","gain":0.7,"tone":0.4,"level_db":-6},)"
    R"({"type":"eq","limit_db":12,"low_hz":100,"low_db":-3,"mid_hz":800,"mid_db":4,"high_hz":5000,"high_db":2},)"
    R"({"type":"delay","time_ms":350,"feedback":0.3,"mix":0.4}]})";

float g_delay[2 * 20000];
omni::Engine g_engine({g_delay, sizeof g_delay / sizeof *g_delay}, kFree);

struct Memory final : omni::SaveMemory {
  bool read(std::size_t /*slot*/, std::uint8_t* out, std::size_t size) override {
    std::memset(out, 0xFF, size);
    return true;
  }
  void start_write(std::size_t /*slot*/, const std::uint8_t* /*data*/,
                   std::size_t /*size*/) override {}
  Progress continue_write() override { return Progress::kDone; }
} g_memory;

struct Wire final : omni::Link {
  std::uint8_t in[1024] = {};
  std::size_t size = 0;
  std::size_t at = 0;
  std::uint8_t reply_type = 0;
  std::size_t read(std::uint8_t* out, std::size_t capacity) override {
    std::size_t count = 0;
    while (count < capacity && at < size) out[count++] = in[at++];
    return count;
  }
  std::size_t write(const std::uint8_t* data, std::size_t count) override {
    reply_type = data[OMNI_MESSAGE_MARKER_BYTES + OMNI_MESSAGE_TYPE_AT];
    return count;
  }
} g_wire;

omni::Link* const g_links[] = {&g_wire};
omni::Control g_control(g_engine, g_memory, g_links, 1);
omni::Config g_config;

// Paints the free stack, runs `work`, and finds how deep it reached.
template <typename Work>
[[gnu::noinline]] std::size_t stack_of(Work work) {
  std::uint32_t* top = nullptr;
  __asm volatile("mov %0, sp" : "=r"(top));
  std::uint32_t* const bottom = top - kPaintedWords;
  for (volatile std::uint32_t* p = bottom; p != top; ++p) *p = kPaint;
  work();
  const volatile std::uint32_t* p = bottom;
  while (p != top && *p == kPaint) ++p;
  return static_cast<std::size_t>(top - p) * sizeof(std::uint32_t);
}

void process_block() {
  static float block[OMNI_MAX_BLOCK_FRAMES];
  for (float& sample : block) sample = 0.1F;
  g_engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
}

bool upload() {
  g_wire.at = 0;
  g_wire.reply_type = 0;
  g_wire.size = omni::write_message(omni::MessageType::kUpload, 1,
                                    reinterpret_cast<const std::uint8_t*>(kConfig),
                                    sizeof kConfig - 1, g_wire.in, sizeof g_wire.in);
  for (std::uint32_t ms = 0; ms < 100 && g_wire.reply_type == 0; ++ms) {
    g_control.poll(ms, {false, true});
    process_block();
  }
  return g_wire.reply_type == static_cast<std::uint8_t>(omni::MessageType::kSaved);
}

}  // namespace

int main() {
  // newlib's printf does not know %zu.
  const auto bytes = [](std::size_t size) { return static_cast<unsigned long>(size); };
  std::printf("objects: Config %lu, Engine %lu, Control %lu bytes\n", bytes(sizeof(omni::Config)),
              bytes(sizeof(omni::Engine)), bytes(sizeof(omni::Control)));
  bool parsed = false;
  const std::size_t parse = stack_of([&] { parsed = !omni::parse_config(kConfig, g_config); });
  bool saved = false;
  const std::size_t whole = stack_of([&] { saved = upload(); });
  // During a crossfade both chains run, which is the deepest that audio gets.
  const bool changing = g_engine.load(g_config) == omni::LoadResult::kAccepted;
  const std::size_t audio = stack_of(process_block);
  std::printf("deepest stack: parse_config %lu, a whole Upload %lu, one audio block %lu bytes\n",
              bytes(parse), bytes(whole), bytes(audio));
  const bool painted_enough = whole < kPaintedWords * sizeof(std::uint32_t);
  return parsed && saved && changing && painted_enough ? 0 : 1;
}
