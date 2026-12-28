// Starts a C++ program on the emulated board. Files and printf go to the PC
// through semihosting. For tests only: the pedal's own startup is Daisy's.
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" {
extern std::uint32_t data_start[], data_end[], data_source[], bss_start[], bss_end[];
extern char heap_start[], heap_end[];
extern std::uint32_t stack_top[];
void initialise_monitor_handles();
void __libc_init_array();
int main();

// Normally supplied by the startup files that this one replaces.
void* __dso_handle = nullptr;
void _init() {}
void _fini() {}

void* _sbrk(std::ptrdiff_t size) {
  static char* next = heap_start;
  if (size > heap_end - next) {
    errno = ENOMEM;
    return reinterpret_cast<void*>(-1);
  }
  char* const given = next;
  next += size;
  return given;
}

[[noreturn]] void reset() {
  auto& access = *reinterpret_cast<volatile std::uint32_t*>(0xE000ED88);
  access = access | (0xFU << 20U);  // Turns the floating-point unit on.
  __asm volatile("dsb\nisb");
  // A division by zero stops the program instead of giving 0.
  auto& control = *reinterpret_cast<volatile std::uint32_t*>(0xE000ED14);
  control = control | (1U << 4U);

  const std::uint32_t* from = data_source;
  for (std::uint32_t* to = data_start; to != data_end; ++to) *to = *from++;
  for (std::uint32_t* to = bss_start; to != bss_end; ++to) *to = 0;
  initialise_monitor_handles();
  __libc_init_array();
  std::exit(main());
}

[[noreturn]] void fault() {
  std::printf("the processor faulted, status %08lx\n",
              static_cast<unsigned long>(*reinterpret_cast<volatile std::uint32_t*>(0xE000ED28)));
  std::exit(1);
}
}

using Handler = void (*)();
[[gnu::section(".vectors"), gnu::used]] const Handler kVectors[] = {
    reinterpret_cast<Handler>(stack_top), reset, fault, fault, fault, fault, fault};
