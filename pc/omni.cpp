// omni: sends a Config to the pedal, and shows what it is playing.
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "omni/message.hpp"
#include "pc/report.hpp"
#include "pc/serial.hpp"

namespace {

using omni::MessageType;

const char* const kUsage =
    "usage: omni upload <config.json> [--link <path>]\n"
    "       omni status [--link <path>]\n"
    "Without --link: $" OMNI_PC_LINK_ENV ", or else " OMNI_PC_DEFAULT_LINK "\n";

struct Options {
  std::string config;  // Empty for status.
  std::string link;
};

bool parse_options(const std::vector<std::string>& args, Options& out) {
  std::vector<std::string> words;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (args[i] == "--link" && i + 1 < args.size()) {
      out.link = args[++i];
    } else if (args[i].rfind("--", 0) == 0) {
      return false;
    } else {
      words.push_back(args[i]);
    }
  }
  if (out.link.empty()) {
    // NOLINTNEXTLINE(concurrency-mt-unsafe): there is only one thread.
    const char* from_environment = std::getenv(OMNI_PC_LINK_ENV);
    out.link =
        from_environment && *from_environment != '\0' ? from_environment : OMNI_PC_DEFAULT_LINK;
  }
  if (words.size() == 1 && words[0] == "status") return true;
  if (words.size() != 2 || words[0] != "upload") return false;
  out.config = words[1];
  return true;
}

using Deadline = std::chrono::steady_clock::time_point;

bool send(omni::pc::SerialLink& link, const std::vector<std::uint8_t>& bytes, Deadline deadline) {
  std::size_t sent = 0;
  while (sent < bytes.size()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    const std::size_t count = link.write(bytes.data() + sent, bytes.size() - sent);
    sent += count;
    if (count == 0) link.wait(true, OMNI_PC_WAIT_STEP_MS);
  }
  return true;
}

// Waits for the reply to message `id`, which `reader` then holds. Other IDs and
// noise are ignored. A Damaged reply counts whatever its ID, which may itself
// have been damaged.
bool receive(omni::pc::SerialLink& link, std::uint16_t id, Deadline deadline,
             omni::MessageReader& reader) {
  const Deadline start = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() <= deadline) {
    const auto now =
        static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - start)
                                       .count());
    std::uint8_t byte = 0;
    if (link.read(&byte, 1) == 0) {
      reader.check_stall(now);
      link.wait(false, OMNI_PC_WAIT_STEP_MS);
      continue;
    }
    if (reader.push(byte, now) != omni::MessageReader::Event::kMessage) continue;
    const omni::Message& reply = reader.message();
    if (reply.type == MessageType::kDamaged ||
        (reply.id == id && reply.type >= MessageType::kSaved)) {
      return true;
    }
  }
  return false;
}

int unreadable_reply() {
  std::fprintf(stderr, "omni: the reply could not be understood\n");
  return 1;
}

int show_status(const omni::Message& reply) {
  omni::Status status;
  if (!omni::read_status(reply.contents, reply.size, status)) return unreadable_reply();
  if (status.why_none == omni::NoConfig::kActive) {
    std::printf("Active Config (%s): ", status.saved ? "saved" : "not saved");
    omni::pc::print_config(status.config);
  } else {
    const std::string_view why = omni::pc::describe(status.why_none);
    std::printf("No Config is active: %.*s\n", static_cast<int>(why.size()), why.data());
  }
  std::printf("Footswitch: %s\n", status.engaged ? "Engaged" : "Bypassed");
  std::printf("9 V supply: %s\n", status.nine_volts ? "present" : "missing");
  return 0;
}

// Returns the exit code. `text` is what was uploaded.
int show_reply(const omni::Message& reply, const Options& options, const std::string& text) {
  const bool uploaded = !options.config.empty();
  if (reply.type == MessageType::kStatus && !uploaded) return show_status(reply);

  if (uploaded && (reply.type == MessageType::kSaved || reply.type == MessageType::kNotSaved)) {
    omni::Config config = {};
    if (!omni::read_record(reply.contents, reply.size, config)) return unreadable_reply();
    const bool saved = reply.type == MessageType::kSaved;
    std::printf("%s",
                saved ? "Saved. Omni is playing "
                      : "NOT SAVED: saving failed, but Omni is playing the Config until it loses "
                        "power: ");
    omni::pc::print_config(config);
    return saved ? 0 : 1;
  }
  if (reply.type == MessageType::kRejected) {
    omni::Rejection rejection;
    if (!omni::read_rejection(reply.contents, reply.size, rejection)) return unreadable_reply();
    omni::pc::print_rejection(uploaded ? options.config : "omni", text, rejection);
    return 1;
  }
  if (reply.type == MessageType::kDamaged && reply.size == 1) {
    std::fprintf(
        stderr, "omni: the message arrived damaged (%s), and nothing changed. Try again.\n",
        reply.contents[0] == static_cast<std::uint8_t>(omni::Damage::kStalled) ? "it stalled"
                                                                               : "wrong checksum");
    return 1;
  }
  if (reply.type == MessageType::kBusy) {
    std::fprintf(stderr,
                 "omni: Omni is busy with another Upload, and nothing changed. Try again.\n");
    return 1;
  }
  return unreadable_reply();
}

int run(const Options& options) {
  const bool uploading = !options.config.empty();
  std::string text;
  if (uploading) {
    // One byte over, to tell a file of the largest size from a larger one.
    if (!omni::pc::read_file(options.config, OMNI_PC_MAX_UPLOAD_BYTES + 1, text)) {
      std::fprintf(stderr, "%s: cannot read the file\n", options.config.c_str());
      return 1;
    }
    if (text.size() > OMNI_PC_MAX_UPLOAD_BYTES) {
      std::fprintf(stderr,
                   "%s: larger than " OMNI_STRINGIZE(
                       OMNI_PC_MAX_UPLOAD_BYTES) " bytes, which no message can carry\n",
                   options.config.c_str());
      return 1;
    }
  }

  omni::pc::SerialLink link;
  if (!link.open(options.link)) {
    const std::string why = std::system_category().message(errno);
    std::fprintf(stderr,
                 "omni: cannot open %s: %s\n"
                 "To start the simulated pedal, run this in another terminal:\n"
                 "  build/omni-sim --link %s\n",
                 options.link.c_str(), why.c_str(), options.link.c_str());
    return 1;
  }

  // Random, so that a late reply to an earlier run cannot be taken for this one.
  const auto id = static_cast<std::uint16_t>(std::random_device{}());
  std::vector<std::uint8_t> message(text.size() + OMNI_MESSAGE_OVERHEAD_BYTES);
  omni::write_message(uploading ? MessageType::kUpload : MessageType::kStatusRequest, id,
                      reinterpret_cast<const std::uint8_t*>(text.data()), text.size(),
                      message.data(), message.size());

  const Deadline deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(OMNI_PC_REPLY_TIMEOUT_MS);
  omni::MessageReader reader;
  if (!send(link, message, deadline) || !receive(link, id, deadline, reader)) {
    std::fprintf(stderr, "omni: no reply within %d s on %s.\n",
                 OMNI_PC_REPLY_TIMEOUT_MS / OMNI_MS_PER_SECOND, options.link.c_str());
    if (uploading) {
      std::fprintf(stderr, "Run `omni status` to see whether the Config is active and saved.\n");
    }
    return 1;
  }
  return show_reply(reader.message(), options, text);
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse_options({argv + (argc > 0 ? 1 : 0), argv + argc}, options)) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  return run(options);
}
