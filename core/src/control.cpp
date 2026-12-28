#include "omni/control.hpp"

#include <algorithm>
#include <string_view>

#include "bytes.hpp"

namespace omni {
namespace {

static_assert(sizeof(Control) <= OMNI_CONTROL_SIZE_CEILING,
              "Control is mostly one message buffer for each Link");

// Contents no longer than this fit in a reply: a Status is the largest.
constexpr std::size_t kContentsMax = OMNI_REPLY_MAX_BYTES - OMNI_MESSAGE_OVERHEAD_BYTES;

// Adds a reply behind whatever the Link has not accepted yet.
template <typename Port>
void queue(Port& port, MessageType type, std::uint16_t id, const std::uint8_t* contents,
           std::size_t size) {
  port.reply_size += write_message(type, id, contents, size, port.reply + port.reply_size,
                                   sizeof port.reply - port.reply_size);
}

template <typename Port>
void reject(Port& port, std::uint16_t id, const Rejection& rejection) {
  std::uint8_t contents[kContentsMax];
  const std::size_t size = write_rejection(rejection, contents, sizeof contents);
  queue(port, MessageType::kRejected, id, contents, size);
}

template <typename Port>
void damaged(Port& port, std::uint16_t id, Damage damage) {
  const auto contents = static_cast<std::uint8_t>(damage);
  queue(port, MessageType::kDamaged, id, &contents, 1);
}

// One write, which may take only part of what is waiting.
template <typename Port>
void flush(Port& port) {
  if (port.reply_size == 0) return;
  const std::size_t left = port.reply_size - port.reply_sent;
  port.reply_sent += std::min(port.link->write(port.reply + port.reply_sent, left), left);
  if (port.reply_sent == port.reply_size) {
    port.reply_size = 0;
    port.reply_sent = 0;
  }
}

}  // namespace

Control::Control(Engine& engine, SaveMemory& memory, Link* const* links, std::size_t link_count)
    : engine_(engine),
      saves_(memory),
      port_count_(std::min<std::size_t>(link_count, OMNI_MAX_LINKS)) {
  for (std::size_t i = 0; i < port_count_; ++i) ports_[i].link = links[i];
}

void Control::start(bool skip_saved) {
  Config config = {};
  // Even when skipping, so that the next save leaves the newest Config alone.
  switch (saves_.load(config)) {
    case Saves::Found::kNothing: why_none_ = NoConfig::kNeverSaved; return;
    case Saves::Found::kUnreadable: why_none_ = NoConfig::kUnreadable; return;
    case Saves::Found::kRejected:
      why_none_ = skip_saved ? NoConfig::kSkipped : NoConfig::kRejected;
      return;
    case Saves::Found::kConfig: break;
  }
  if (skip_saved) {
    why_none_ = NoConfig::kSkipped;
  } else if (engine_.load(config) != LoadResult::kAccepted) {
    why_none_ = NoConfig::kRejected;
  } else {
    active_ = config;
    why_none_ = NoConfig::kActive;
    saved_ = true;
  }
}

Status Control::status(Panel panel) const {
  Status status;
  status.why_none = why_none_;
  status.saved = saved_;
  status.engaged = panel.engaged;
  status.nine_volts = panel.nine_volts;
  if (why_none_ == NoConfig::kActive) status.config = active_;
  return status;
}

void Control::poll(std::uint32_t now_ms, Panel panel) {
  advance_upload();
  for (std::size_t i = 0; i < port_count_; ++i) {
    Port& port = ports_[i];
    flush(port);
    for (int budget = OMNI_LINK_BYTES_PER_POLL; budget > 0 && listening(port); --budget) {
      std::uint8_t byte = 0;
      if (port.link->read(&byte, 1) == 0) break;
      handle(i, port.reader.push(byte, now_ms), panel);
    }
    if (listening(port)) handle(i, port.reader.check_stall(now_ms), panel);
  }
}

// A Link's next message waits until its reply is out. A message already
// arriving is read on, or leaving it unread would look like a stall.
bool Control::listening(const Port& port) { return port.reply_size == 0 || port.reader.partway(); }

void Control::advance_upload() {
  if (phase_ == Phase::kChanging && !engine_.changing()) {
    saves_.start(active_);
    phase_ = Phase::kSaving;
  } else if (phase_ == Phase::kSaving) {
    const SaveMemory::Progress progress = saves_.step();
    if (progress == SaveMemory::Progress::kWorking) return;
    saved_ = progress == SaveMemory::Progress::kDone;
    phase_ = Phase::kIdle;

    std::uint8_t contents[kContentsMax];
    const std::size_t size = write_record(active_, contents, sizeof contents);
    Port& port = ports_[upload_port_];
    queue(port, saved_ ? MessageType::kSaved : MessageType::kNotSaved, upload_id_, contents, size);
    flush(port);
  }
}

void Control::handle(std::size_t port_index, MessageReader::Event event, Panel panel) {
  if (event == MessageReader::Event::kNone) return;
  Port& port = ports_[port_index];
  const Message& message = port.reader.message();

  switch (event) {
    case MessageReader::Event::kNone: return;
    case MessageReader::Event::kBadChecksum: damaged(port, message.id, Damage::kChecksum); break;
    case MessageReader::Event::kStalled: damaged(port, message.id, Damage::kStalled); break;
    case MessageReader::Event::kMessage:
    case MessageReader::Event::kTooLarge:
    case MessageReader::Event::kUnsupported:
      // Omni's own kinds of message are never answered, so two ends cannot loop.
      if (message.type >= MessageType::kSaved) return;
      if (event == MessageReader::Event::kTooLarge) {
        Rejection rejection;
        rejection.reason = static_cast<std::uint8_t>(ConfigError::kTooLarge);
        reject(port, message.id, rejection);
      } else if (event == MessageReader::Event::kMessage && message.type == MessageType::kUpload) {
        upload(port_index, message);
      } else if (event == MessageReader::Event::kMessage &&
                 message.type == MessageType::kStatusRequest) {
        std::uint8_t contents[kContentsMax];
        const std::size_t size = write_status(status(panel), contents, sizeof contents);
        queue(port, MessageType::kStatus, message.id, contents, size);
      } else {
        Rejection rejection;
        rejection.reason = Rejection::kUnsupported;
        reject(port, message.id, rejection);
      }
      break;
  }
  flush(port);
}

void Control::upload(std::size_t port_index, const Message& message) {
  Port& port = ports_[port_index];
  // The Engine is also changing just after power-up.
  if (phase_ != Phase::kIdle || engine_.changing()) {
    queue(port, MessageType::kBusy, message.id, nullptr, 0);
    return;
  }

  Config config = {};
  const std::string_view text = ByteReader(message.contents, message.size).text(message.size);
  const ConfigFault fault = parse_config(text, config);
  if (fault) {
    reject(port, message.id,
           {static_cast<std::uint8_t>(fault.error), fault.effect, fault.offset, fault.key});
    return;
  }
  const LoadResult result = engine_.load(config);
  if (result != LoadResult::kAccepted) {
    Rejection rejection;
    rejection.reason =
        static_cast<std::uint8_t>(Rejection::kLoadBase + static_cast<std::uint8_t>(result));
    reject(port, message.id, rejection);
    return;
  }

  active_ = config;
  why_none_ = NoConfig::kActive;
  saved_ = false;
  phase_ = Phase::kChanging;
  upload_port_ = static_cast<std::uint8_t>(port_index);
  upload_id_ = message.id;
}

}  // namespace omni
