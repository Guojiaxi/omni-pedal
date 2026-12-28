#include "pc/serial.hpp"

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <thread>

namespace omni::pc {

bool make_raw(int fd) {
  termios settings = {};
  if (tcgetattr(fd, &settings) != 0) return false;
  cfmakeraw(&settings);
  // No modem lines to wait for. A USB serial port ignores the speed.
  settings.c_cflag |= static_cast<tcflag_t>(CLOCAL | CREAD);
  return tcsetattr(fd, TCSANOW, &settings) == 0;
}

SerialLink::~SerialLink() { close(); }

void SerialLink::close() {
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
}

bool SerialLink::open(const std::string& path) {
  close();
  // O_NOCTTY: the device must not become this program's terminal.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open() is declared so.
  const int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return false;
  adopt(fd);
  return make_raw(fd_) && tcflush(fd_, TCIFLUSH) == 0;
}

void SerialLink::adopt(int fd) {
  close();
  fd_ = fd;
}

std::size_t SerialLink::read(std::uint8_t* out, std::size_t capacity) {
  const ssize_t count = ::read(fd_, out, capacity);
  return count > 0 ? static_cast<std::size_t>(count) : 0;
}

std::size_t SerialLink::write(const std::uint8_t* data, std::size_t size) {
  const ssize_t count = ::write(fd_, data, size);
  return count > 0 ? static_cast<std::size_t>(count) : 0;
}

void SerialLink::wait(bool to_write, int timeout_ms) const {
  pollfd watched = {fd_, static_cast<short>(to_write ? POLLOUT : POLLIN), 0};
  // A device that has gone away is always "ready", so sleep instead of spinning.
  if (::poll(&watched, 1, timeout_ms) > 0 &&
      (static_cast<unsigned>(watched.revents) & static_cast<unsigned>(POLLHUP | POLLERR)) != 0) {
    std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
  }
}

}  // namespace omni::pc
