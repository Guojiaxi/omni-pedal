// The smallest firmware that uses the whole core. It is linked but never run, to
// show how much flash the core takes and that it does not bring in the heap.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "omni/control.hpp"

namespace {

// Stands in for a peripheral, so that nothing is optimised away.
volatile std::uint8_t g_port;
volatile float g_speaker;
float g_delay[2];

struct Flash final : omni::SaveMemory {
  bool read(std::size_t /*slot*/, std::uint8_t* out, std::size_t size) override {
    std::memset(out, g_port, size);
    return true;
  }
  void start_write(std::size_t slot, const std::uint8_t* data, std::size_t size) override {
    g_port = data[slot < size ? slot : 0];
  }
  Progress continue_write() override { return g_port != 0 ? Progress::kDone : Progress::kWorking; }
};

struct Usb final : omni::Link {
  std::size_t read(std::uint8_t* out, std::size_t /*capacity*/) override {
    *out = g_port;
    return 1;
  }
  std::size_t write(const std::uint8_t* data, std::size_t size) override {
    g_port = data[size - 1];
    return size;
  }
};

}  // namespace

extern "C" void _init() {}

int main() {
  static omni::Engine engine({g_delay, 2}, {{0.1F, 0.1F, 0.1F}, 0.1F, 0.4F});
  static Flash flash;
  static Usb usb;
  static omni::Link* const links[] = {&usb};
  static omni::Control control(engine, flash, links, 1);
  control.start(g_port != 0);
  for (std::uint32_t ms = 0;; ++ms) {
    float block[OMNI_MAX_BLOCK_FRAMES] = {static_cast<float>(g_port)};
    control.poll(ms, {false, true});
    engine.set_strength(block[0]);
    engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
    g_speaker = block[0];
  }
}
