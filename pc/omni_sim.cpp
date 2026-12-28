// omni-sim: the pedal without its hardware. The real core answers messages on a
// pseudo-terminal, runs the audio path on silence and saves to a file.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "omni/control.hpp"
#include "pc/report.hpp"
#include "pc/serial.hpp"

namespace {

using Clock = std::chrono::steady_clock;
using Event = omni::MessageReader::Event;

const char* const kUsage =
    "usage: omni-sim [--link <path>] [--save <path>] [--second-link <path>]\n"
    "                [--engaged] [--no-9v] [--skip-saved] [--fail-saves] [--slow-saves <ms>]\n";

struct Options {
  std::string link = OMNI_PC_DEFAULT_LINK;
  std::string second_link;  // Empty for one Link.
  std::string save = OMNI_PC_DEFAULT_SAVE;
  bool engaged = false;
  bool nine_volts = true;
  bool skip_saved = false;
  bool fail_saves = false;
  long slow_ms = 0;  // The time each save takes, if not 0.
};

bool parse_options(const std::vector<std::string>& args, Options& out) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    const bool value = i + 1 < args.size();
    if (arg == "--engaged") {
      out.engaged = true;
    } else if (arg == "--no-9v") {
      out.nine_volts = false;
    } else if (arg == "--skip-saved") {
      out.skip_saved = true;
    } else if (arg == "--fail-saves") {
      out.fail_saves = true;
    } else if (arg == "--link" && value) {
      out.link = args[++i];
    } else if (arg == "--second-link" && value) {
      out.second_link = args[++i];
    } else if (arg == "--save" && value) {
      out.save = args[++i];
    } else if (arg == "--slow-saves" && value) {
      char* end = nullptr;
      const char* text = args[++i].c_str();
      out.slow_ms = std::strtol(text, &end, 10);
      if (end == text || *end != '\0' || out.slow_ms < 0) return false;
    } else {
      return false;
    }
  }
  return out.link != out.second_link;
}

std::string last_error() { return std::system_category().message(errno); }

// The two slots, one after the other in a file, written a little at a time.
class FileMemory final : public omni::SaveMemory {
 public:
  explicit FileMemory(const Options& options)
      : path_(options.save), fail_(options.fail_saves), slow_ms_(options.slow_ms) {}
  ~FileMemory() override { close(); }
  FileMemory(const FileMemory&) = delete;
  FileMemory& operator=(const FileMemory&) = delete;

  bool read(std::size_t slot, std::uint8_t* out, std::size_t size) override {
    std::memset(out, 0, size);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open() is declared so.
    const int fd = ::open(path_.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT;  // No file yet: nothing was ever saved.
    const bool read = pread(fd, out, size, offset_of(slot)) >= 0;
    ::close(fd);
    return read;
  }

  void start_write(std::size_t slot, const std::uint8_t* data, std::size_t size) override {
    close();
    data_ = data;
    size_ = size;
    written_ = 0;
    offset_ = offset_of(slot);
    started_ = Clock::now();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open() is declared so.
    fd_ = ::open(path_.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (fd_ < 0) std::printf("cannot open %s: %s\n", path_.c_str(), last_error().c_str());
    std::printf("saving to slot %zu\n", slot);
  }

  Progress continue_write() override {
    // An injected failure stops halfway and leaves what it wrote.
    const std::size_t end = fail_ ? size_ / 2 : size_;
    std::size_t target = std::min(end, written_ + OMNI_PC_SAVE_STEP_BYTES);
    bool waiting = false;
    if (slow_ms_ > 0) {
      const auto spent =
          std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started_).count();
      waiting = spent < slow_ms_;
      if (waiting) {
        const double share = static_cast<double>(spent) / static_cast<double>(slow_ms_);
        target = static_cast<std::size_t>(share * static_cast<double>(end));
      } else {
        target = end;
      }
    }
    if (target > written_) {
      const std::size_t count = target - written_;
      if (fd_ < 0 || pwrite(fd_, data_ + written_, count, offset_ + static_cast<off_t>(written_)) !=
                         static_cast<ssize_t>(count)) {
        return finish(false);
      }
      written_ = target;
    }
    if (written_ < end || waiting) return Progress::kWorking;
    return finish(!fail_ && fsync(fd_) == 0);
  }

 private:
  static off_t offset_of(std::size_t slot) {
    return static_cast<off_t>(slot * OMNI_SAVE_SLOT_BYTES);
  }
  void close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }
  Progress finish(bool saved) {
    close();
    std::printf("%s\n", saved ? "save finished" : "save failed");
    return saved ? Progress::kDone : Progress::kFailed;
  }

  std::string path_;
  bool fail_;
  long slow_ms_;
  const std::uint8_t* data_ = nullptr;
  std::size_t size_ = 0;
  std::size_t written_ = 0;
  off_t offset_ = 0;
  Clock::time_point started_;
  int fd_ = -1;
};

const char* name_of(omni::MessageType type) {
  switch (type) {
    case omni::MessageType::kUpload: return "an Upload";
    case omni::MessageType::kStatusRequest: return "a Status request";
    case omni::MessageType::kSaved: return "Saved";
    case omni::MessageType::kNotSaved: return "Not saved";
    case omni::MessageType::kRejected: return "Rejected";
    case omni::MessageType::kDamaged: return "Damaged";
    case omni::MessageType::kBusy: return "Busy";
    case omni::MessageType::kStatus: return "Status";
  }
  return "a message of unknown type";
}

// One end of a pseudo-terminal, reached through a symbolic link. It is the
// pedal's Link, and prints a line for each message that crosses it.
class Port final : public omni::Link {
 public:
  explicit Port(const std::uint32_t& now_ms) : now_ms_(now_ms) {}
  Port(const Port&) = delete;
  Port& operator=(const Port&) = delete;
  ~Port() override {
    // Only if it is still ours: another omni-sim may have replaced it.
    if (!path_.empty() && target_of(path_) == device_) unlink(path_.c_str());
    if (held_ >= 0) ::close(held_);
  }

  bool open(const std::string& path) {
    const int fd = posix_openpt(O_RDWR | O_NOCTTY);
    char device[OMNI_PC_DEVICE_NAME_BYTES] = {};
    if (fd < 0 || grantpt(fd) != 0 || unlockpt(fd) != 0 ||
        ptsname_r(fd, device, sizeof device) != 0 ||
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): fcntl() is declared so.
        fcntl(fd, F_SETFL, O_NONBLOCK) != 0) {
      std::fprintf(stderr, "cannot make a pseudo-terminal: %s\n", last_error().c_str());
      return false;
    }
    end_.adopt(fd);
    // Held open, so that the terminal lasts while clients come and go.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open() is declared so.
    held_ = ::open(device, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (held_ < 0 || !omni::pc::make_raw(held_)) {
      std::fprintf(stderr, "cannot set up %s: %s\n", device, last_error().c_str());
      return false;
    }

    struct stat there = {};
    if (lstat(path.c_str(), &there) == 0) {
      if (!S_ISLNK(there.st_mode)) {
        std::fprintf(stderr, "%s exists and is not a symbolic link, so it is left alone\n",
                     path.c_str());
        return false;
      }
      unlink(path.c_str());  // Left by an omni-sim that did not stop cleanly.
    }
    if (symlink(device, path.c_str()) != 0) {
      std::fprintf(stderr, "cannot make the link %s: %s\n", path.c_str(), last_error().c_str());
      return false;
    }
    path_ = path;
    device_ = device;
    std::printf("link %s -> %s\n", path.c_str(), device);
    return true;
  }

  std::size_t read(std::uint8_t* out, std::size_t capacity) override {
    const std::size_t count = end_.read(out, capacity);
    for (std::size_t i = 0; i < count; ++i) log("received", received_, out[i]);
    return count;
  }
  std::size_t write(const std::uint8_t* data, std::size_t size) override {
    const std::size_t count = end_.write(data, size);
    for (std::size_t i = 0; i < count; ++i) log("sent", sent_, data[i]);
    return count;
  }

 private:
  static std::string target_of(const std::string& path) {
    char target[OMNI_PC_DEVICE_NAME_BYTES] = {};
    const ssize_t size = readlink(path.c_str(), target, sizeof target);
    return size > 0 ? std::string(target, static_cast<std::size_t>(size)) : std::string();
  }

  void log(const char* verb, omni::MessageReader& reader, std::uint8_t byte) {
    const Event event = reader.push(byte, now_ms_);
    const omni::Message& message = reader.message();
    switch (event) {
      case Event::kNone: return;
      case Event::kMessage:
        std::printf("%s: %s %s, id %u, %zu bytes of contents\n", path_.c_str(), verb,
                    name_of(message.type), message.id, message.size);
        return;
      case Event::kTooLarge:
        std::printf("%s: %s a message that is too large\n", path_.c_str(), verb);
        return;
      case Event::kUnsupported:
        std::printf("%s: %s a message of another protocol version\n", path_.c_str(), verb);
        return;
      case Event::kBadChecksum:
      case Event::kStalled: std::printf("%s: %s a damaged message\n", path_.c_str(), verb); return;
    }
  }

  const std::uint32_t& now_ms_;
  omni::pc::SerialLink end_;
  omni::MessageReader received_;
  omni::MessageReader sent_;
  std::string path_;
  std::string device_;
  int held_ = -1;
};

// Set by a signal, read by both threads.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
std::atomic<bool> g_stop{false};
static_assert(std::atomic<bool>::is_always_lock_free, "a signal handler may only set it then");

void stop(int /*signal*/) { g_stop.store(true); }

void catch_signals() {
  struct sigaction action = {};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): sigaction is declared so.
  action.sa_handler = stop;
  sigemptyset(&action.sa_mask);
  for (const int signal : {SIGINT, SIGTERM, SIGHUP}) sigaction(signal, &action, nullptr);
}

// Stands in for the audio interrupt: a block of silence every millisecond.
void play(omni::Engine& engine) {
  float block[OMNI_MAX_BLOCK_FRAMES] = {};
  Clock::time_point next = Clock::now();
  while (!g_stop.load()) {
    std::fill(std::begin(block), std::end(block), 0.0F);
    engine.process(block, block, OMNI_MAX_BLOCK_FRAMES);
    next += std::chrono::milliseconds(1);
    // After the computer has slept, carry on from now instead of catching up.
    next = std::max(next, Clock::now() - std::chrono::milliseconds(OMNI_PC_AUDIO_CATCH_UP_MS));
    std::this_thread::sleep_until(next);
  }
}

int simulate(const Options& options) {
  std::uint32_t now_ms = 0;
  Port first(now_ms);
  Port second(now_ms);
  const bool two = !options.second_link.empty();
  if (!first.open(options.link) || (two && !second.open(options.second_link))) return 1;

  std::vector<float> delay(OMNI_PC_DELAY_FRAMES);
  omni::Engine engine({delay.data(), delay.size()}, omni::pc::kPlaceholderCosts);
  FileMemory memory(options);
  omni::Link* links[] = {&first, &second};
  omni::Control control(engine, memory, links, two ? 2 : 1);
  // Without 9 V the pedal stays Bypassed.
  const omni::Panel panel = {options.engaged && options.nine_volts, options.nine_volts};

  control.start(options.skip_saved);
  const omni::Status status = control.status(panel);
  if (status.why_none == omni::NoConfig::kActive) {
    std::printf("power-up: loaded \"%s\"\n", status.config.name);
  } else {
    const std::string_view why = omni::pc::describe(status.why_none);
    std::printf("power-up: no Config, because %.*s\n", static_cast<int>(why.size()), why.data());
  }

  std::thread audio(play, std::ref(engine));
  // An Upload during the crossfade into the saved Config would be answered Busy.
  while (engine.changing() && !g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  std::printf("ready: press Ctrl+C to stop\n");
  const Clock::time_point start = Clock::now();
  while (!g_stop.load()) {
    now_ms = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
    control.poll(now_ms, panel);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  audio.join();
  std::printf("stopped\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse_options({argv + (argc > 0 ? 1 : 0), argv + argc}, options)) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  // One line per event, also when the output goes to a file or a pipe.
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  // Before the links exist, so that a signal always removes them.
  catch_signals();
  return simulate(options);
}
