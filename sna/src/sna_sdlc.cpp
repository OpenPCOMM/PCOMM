// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_sdlc.h"

#include <algorithm>
#include <array>
#include <utility>

namespace openpcomm::sna {

namespace {

constexpr std::uint8_t kFlag = 0x7e, kEscape = 0x7d, kEscapeChange = 0x20;
constexpr std::uint8_t kBroadcast = 0xff;
// The control fields (figure 1-5), without the poll or final bit.
constexpr std::uint8_t kPollFinal = 0x10;
constexpr std::uint8_t kReady = 0x01, kNotReady = 0x05;
constexpr std::uint8_t kSetNormalMode = 0x83, kDisconnect = 0x43, kAcknowledge = 0x63, kDisconnectedMode = 0x0f,
                       kFrameReject = 0x87, kExchangeId = 0xaf, kTest = 0xe3;
// The causes of a frame reject.
constexpr std::uint8_t kBadCommand = 0x01, kBadCount = 0x08;
constexpr int kModulus = 8;
// A frame that is longer than this is an error of the line.
constexpr std::size_t kMaxFrame = 65536;

/// Make the table for the check sequence, one entry for each byte.
constexpr std::array<std::uint16_t, 256> make_check_table() {
  std::array<std::uint16_t, 256> table{};
  for (unsigned i = 0; i < table.size(); ++i) {
    unsigned value = i;
    for (int bit = 0; bit < 8; ++bit) {
      value = (value & 1) != 0 ? value >> 1 ^ 0x8408 : value >> 1;
    }
    table[i] = static_cast<std::uint16_t>(value);
  }
  return table;
}

constexpr std::array<std::uint16_t, 256> kCheckTable = make_check_table();

// The end of each frame of the emulated line.
constexpr std::array<std::uint8_t, 3> kEmulatedEnd{0x47, 0x0f, kFlag};

}  // namespace

// ---------------------------------------------------------------------------
// The form of the frames

std::uint16_t StartStopCode::check_sequence(ByteView data) {
  unsigned value = 0xffff;
  for (const std::uint8_t byte : data) {
    value = value >> 8 ^ kCheckTable[(value ^ byte) & 0xff];
  }
  return static_cast<std::uint16_t>(~value);
}

Bytes StartStopCode::encode(ByteView frame) const {
  Bytes out{kFlag};
  out.reserve(frame.size() + 8);
  const auto put = [&out](std::uint8_t byte) {
    if (byte == kFlag || byte == kEscape) {
      out.push_back(kEscape);
      byte ^= kEscapeChange;
    }
    out.push_back(byte);
  };
  std::ranges::for_each(frame, put);
  // The low byte goes first.
  const std::uint16_t check = check_sequence(frame);
  put(static_cast<std::uint8_t>(check));
  put(static_cast<std::uint8_t>(check >> 8));
  out.push_back(kFlag);
  return out;
}

std::vector<Bytes> StartStopCode::decode(ByteView data) {
  std::vector<Bytes> frames;
  for (const std::uint8_t byte : data) {
    if (byte == kFlag) {
      // A frame has an address, a control field and the check sequence.
      // An escape byte before the flag stops the frame.
      if (frame_.size() >= 4 && !escaped_ && !too_long_) {
        const ByteView content = ByteView(frame_).first(frame_.size() - 2);
        const std::uint16_t check = check_sequence(content);
        if (frame_[content.size()] == (check & 0xff) && frame_[content.size() + 1] == check >> 8) {
          frames.emplace_back(content.begin(), content.end());
        }
      }
      reset();
    } else if (byte == kEscape) {
      escaped_ = true;
    } else if (frame_.size() < kMaxFrame) {
      frame_.push_back(std::exchange(escaped_, false) ? byte ^ kEscapeChange : byte);
    } else {
      too_long_ = true;
    }
  }
  return frames;
}

void StartStopCode::reset() {
  frame_.clear();
  escaped_ = too_long_ = false;
}

Bytes EmulatedLineCode::encode(ByteView frame) const {
  Bytes out{kFlag};
  append(out, frame);
  append(out, kEmulatedEnd);
  return out;
}

std::vector<Bytes> EmulatedLineCode::decode(ByteView data) {
  append(input_, data);
  std::vector<Bytes> frames;
  auto at = input_.begin();
  while (true) {
    // The line can send clock bytes and flags between the frames.
    at = std::find_if(at, input_.end(), [](std::uint8_t byte) { return byte != kFlag && byte != 0x00 && byte != 0xaa; });
    if (input_.end() - at < 2) {
      break;
    }
    const auto end = std::search(at + 2, input_.end(), kEmulatedEnd.begin(), kEmulatedEnd.end());
    if (end == input_.end()) {
      break;
    }
    frames.emplace_back(at, end);
    at = end + kEmulatedEnd.size();
  }
  input_.erase(input_.begin(), at);
  if (input_.size() > kMaxFrame) {
    input_.clear();
  }
  return frames;
}

// ---------------------------------------------------------------------------
// The station

SdlcLink::SdlcLink(std::unique_ptr<Link> line, std::unique_ptr<FrameCode> code, Options options)
    : line_(std::move(line)), code_(std::move(code)), options_(options) {
  options_.window = std::clamp(options_.window, 1, kModulus - 1);
}

void SdlcLink::open() {
  close();
  line_->open();
  last_frame_ = Clock::now();
  set_state(LinkState::Connecting);
}

void SdlcLink::close() {
  // A secondary station cannot send without a poll. The host sees the end
  // of the line.
  line_->close();
  code_->reset();
  reset_counts();
  set_state(LinkState::Closed);
}

/// Go to the state at the start of a connection.
void SdlcLink::reset_counts() {
  output_.clear();
  sent_ = acknowledged_ = expected_ = 0;
  host_busy_ = false;
}

std::vector<Bytes> SdlcLink::poll() {
  std::vector<Bytes> parts;
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return parts;
  }
  const Clock::time_point now = Clock::now();
  for (const Bytes& frame : code_->decode(line_->poll())) {
    if (frame[0] == options_.address || frame[0] == kBroadcast) {
      last_frame_ = now;
      receive(frame, parts);
    }
  }
  if (line_->state() == LinkState::Failed) {
    set_state(LinkState::Failed, line_->error());
  } else if (state() == LinkState::Open && now - last_frame_ > options_.idle_limit) {
    line_->close();
    set_state(LinkState::Failed, "The host does not poll this station.");
  }
  return parts;
}

/// Use a frame for this station.
/// @param frame  The address, the control field and the information.
/// @param parts  Gets the information of a numbered frame.
void SdlcLink::receive(ByteView frame, std::vector<Bytes>& parts) {
  const std::uint8_t control = frame[1];
  const bool poll = (control & kPollFinal) != 0;
  const ByteView data = frame.subspan(2);
  const int next = control >> 5;
  if ((control & 0x03) == 0x03) {
    on_unnumbered(static_cast<std::uint8_t>(control & ~kPollFinal), poll, data);
    return;
  }
  if (state() != LinkState::Open) {
    if (poll) {
      send_frame(kDisconnectedMode | kPollFinal);
    }
    return;
  }
  const int count = (next - acknowledged_ + kModulus) % kModulus;
  if (count > sent_) {
    reject(control, kBadCount);
    return;
  }
  acknowledge(count);
  if ((control & 0x01) == 0) {
    // The host sends a frame again if it arrives with an incorrect number.
    if ((control >> 1 & 7) == expected_) {
      expected_ = (expected_ + 1) % kModulus;
      parts.emplace_back(data.begin(), data.end());
    }
  } else {
    host_busy_ = (control & 0x0f) == kNotReady;
  }
  if (poll) {
    answer_poll();
  }
}

/// Return the data that identifies this node (XID).
Bytes SdlcLink::exchange_id() const {
  const bool controller = options_.identity.type == NodeType::Type1;
  // A node of type 2 sends a fixed format. A 5250 controller sends its
  // length, the longest frame, and that it does not use segments.
  Bytes out = controller ? Bytes{0x11, 0x14} : Bytes{0x02, 0x00};
  append32(out, options_.identity.value());
  if (controller) {
    append(out, Bytes{0x00, 0x00, 0x00, 0x30});
    append16(out, static_cast<int>(options_.maximum));
    out.resize(out[1]);
  }
  return out;
}

/// Use a command without a number.
/// @param command  The control field without the poll bit.
/// @param poll     True if the host waits for the answer.
/// @param data     The information.
void SdlcLink::on_unnumbered(std::uint8_t command, bool poll, ByteView data) {
  const std::uint8_t final = poll ? kPollFinal : 0;
  switch (command) {
    case kSetNormalMode:
      reset_counts();
      send_frame(kAcknowledge | final);
      set_state(LinkState::Open);
      break;
    case kDisconnect:
      send_frame((state() == LinkState::Open ? kAcknowledge : kDisconnectedMode) | final);
      reset_counts();
      set_state(LinkState::Connecting);
      break;
    case kExchangeId: send_frame(kExchangeId | final, exchange_id()); break;
    case kTest: send_frame(kTest | final, data); break;
    default: reject(command, kBadCommand); break;
  }
}

/// Remove the parts that the host has.
/// @param count  The number of these parts.
void SdlcLink::acknowledge(int count) {
  output_.erase(output_.begin(), output_.begin() + count);
  sent_ -= count;
  acknowledged_ = (acknowledged_ + count) % kModulus;
}

/// Send the parts that the host does not have, or tell that there are none.
void SdlcLink::answer_poll() {
  const int count = host_busy_ ? 0 : std::min(static_cast<int>(output_.size()), options_.window);
  const int receive_count = expected_ << 5;
  if (count == 0) {
    send_frame(static_cast<std::uint8_t>(receive_count | kPollFinal | kReady));
    return;
  }
  for (int i = 0; i < count; ++i) {
    const int number = (acknowledged_ + i) % kModulus;
    const int final = i + 1 == count ? kPollFinal : 0;
    send_frame(static_cast<std::uint8_t>(receive_count | final | number << 1), output_[static_cast<std::size_t>(i)]);
  }
  sent_ = std::max(sent_, count);
}

/// Tell the host that a command is not correct.
/// @param command  The control field of the command.
/// @param cause    The bits that tell the cause.
void SdlcLink::reject(std::uint8_t command, std::uint8_t cause) {
  const int next = (acknowledged_ + sent_) % kModulus;
  send_frame(kFrameReject | kPollFinal, Bytes{command, static_cast<std::uint8_t>(expected_ << 5 | next << 1), cause});
}

/// Send a frame from this station.
/// @param control  The control field.
/// @param data     The information.
void SdlcLink::send_frame(std::uint8_t control, ByteView data) {
  Bytes frame{options_.address, control};
  append(frame, data);
  line_->send(code_->encode(frame));
}

}  // namespace openpcomm::sna
