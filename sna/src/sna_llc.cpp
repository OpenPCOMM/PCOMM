// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_llc.h"

#include <algorithm>
#include <utility>

namespace openpcomm::sna {

namespace {

constexpr std::size_t kAddresses = 12, kHeader = 14, kMinimumFrame = 60;
// A larger value in the length field is the type of a different protocol.
constexpr std::size_t kMaximumLength = 1500;
constexpr std::uint8_t kNullService = 0x00, kResponse = 0x01;

// The control fields. The poll or final bit of the ones with one byte is
// X'10', and of the ones with two bytes X'01' in the second byte.
constexpr std::uint8_t kFlag1 = 0x10, kFlag2 = 0x01;
constexpr std::uint8_t kReady = 0x01, kNotReady = 0x05, kReject = 0x09;
constexpr std::uint8_t kSetBalancedMode = 0x6f, kDisconnect = 0x43, kAcknowledge = 0x63, kDisconnectedMode = 0x0f,
                       kFrameReject = 0x87, kExchangeId = 0xaf, kTest = 0xe3;
constexpr std::uint8_t kBadCount = 0x08;

/// Return the control field of a frame without a number.
Bytes unnumbered(std::uint8_t control, bool flag) {
  return {static_cast<std::uint8_t>(control | (flag ? kFlag1 : 0))};
}

}  // namespace

// ---------------------------------------------------------------------------
// The addresses

std::optional<MacAddress> read_mac_address(const std::string& text) {
  MacAddress out{};
  std::size_t digits = 0;
  for (const char c : text) {
    if (c == ':' || c == '-' || c == '.') {
      if (digits % 2 != 0) {
        return std::nullopt;
      }
      continue;
    }
    const int value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (value < 0 || digits == 2 * out.size()) {
      return std::nullopt;
    }
    std::uint8_t& byte = out[digits++ / 2];
    byte = static_cast<std::uint8_t>(byte << 4 | value);
  }
  return digits == 2 * out.size() ? std::optional(out) : std::nullopt;
}

std::string to_text(const MacAddress& address) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out;
  for (const std::uint8_t byte : address) {
    if (!out.empty()) {
      out += ':';
    }
    out += kDigits[byte >> 4];
    out += kDigits[byte & 15];
  }
  return out;
}

MacAddress reverse_bits(MacAddress address) {
  for (std::uint8_t& byte : address) {
    int out = 0;
    for (int bit = 0; bit < 8; ++bit) {
      out |= (byte >> bit & 1) << (7 - bit);
    }
    byte = static_cast<std::uint8_t>(out);
  }
  return address;
}

// ---------------------------------------------------------------------------
// The connection

LlcLink::LlcLink(std::unique_ptr<FramePort> port, Options options)
    : port_(std::move(port)), options_(std::move(options)) {
  options_.window = std::clamp(options_.window, 1, 127);
  options_.maximum = std::min(options_.maximum, kMaximumLength - 4);
}

void LlcLink::open() {
  close();
  port_->open();
  if (port_->state() != LinkState::Open) {
    set_state(LinkState::Failed, port_->error());
    return;
  }
  set_state(LinkState::Connecting);
  start(Step::Find);
}

void LlcLink::close() {
  if (state() == LinkState::Open) {
    send_frame(options_.host_service, false, unnumbered(kDisconnect, true));
  }
  port_->close();
  window_.reset();
  set_state(LinkState::Closed);
}

/// Release the adapter and tell the error.
void LlcLink::fail(const std::string& error) {
  port_->close();
  window_.reset();
  set_state(LinkState::Failed, error);
}

/// Go to a step, and do its first work.
void LlcLink::start(Step step) {
  step_ = step;
  tries_ = 0;
  if (step != Step::Connected) {
    window_.reset();
    ask();
  }
}

/// Send the question of a step, and wait for the answer.
void LlcLink::ask() {
  ++tries_;
  if (step_ == Step::Find) {
    send_frame(kNullService, false, unnumbered(kTest, true));
  } else {
    // An XID without data asks the host to start the exchange.
    send_frame(options_.host_service, false, unnumbered(kExchangeId, true));
  }
  start_timer(options_.reply_time);
}

/// The host starts the connection, or starts it again.
void LlcLink::connect() {
  window_.reset();
  host_busy_ = checks_ = rejected_ = owes_answer_ = false;
  start(Step::Connected);
  start_timer(options_.idle_time);
  set_state(LinkState::Open);
}

std::vector<Bytes> LlcLink::poll() {
  std::vector<Bytes> parts;
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return parts;
  }
  for (const Bytes& bytes : port_->poll()) {
    if (const std::optional<Frame> frame = read(bytes)) {
      receive(*frame, parts);
      if (state() == LinkState::Failed) {
        return parts;
      }
    }
  }
  if (port_->state() == LinkState::Failed) {
    fail(port_->error());
    return parts;
  }
  on_time(options_.now());
  if (state() == LinkState::Open) {
    transmit();
    if (owes_answer_) {
      send_supervisory(kReady, true, false);
    }
  }
  return parts;
}

/// Read the header of a frame.
/// @return Nothing if the frame is not for this connection.
std::optional<LlcLink::Frame> LlcLink::read(ByteView bytes) const {
  if (bytes.size() < kHeader + 3 || !std::ranges::equal(bytes.subspan(6, 6), options_.host)) {
    return std::nullopt;
  }
  const auto length = static_cast<std::size_t>(read16(bytes, kAddresses));
  if (length > kMaximumLength || length < 3 || bytes.size() < kHeader + length) {
    return std::nullopt;
  }
  const ByteView body = bytes.subspan(kHeader, length);
  Frame out;
  out.service = body[0];
  out.response = (body[1] & kResponse) != 0;
  const int partner = body[1] & ~kResponse;
  if ((out.service != options_.service && out.service != kNullService) ||
      (partner != options_.host_service && partner != kNullService)) {
    return std::nullopt;
  }
  out.control = body[2];
  const bool has_count = (out.control & 3) != 3;
  if (has_count) {
    if (length < 4) {
      return std::nullopt;
    }
    out.count = body[3];
  }
  out.data = body.subspan(has_count ? 4 : 3);
  return out;
}

/// Use a frame of the host.
/// @param parts  Gets the data of a numbered frame.
void LlcLink::receive(const Frame& frame, std::vector<Bytes>& parts) {
  if ((frame.control & 3) == 3) {
    on_unnumbered(frame);
  } else if (step_ == Step::Connected) {
    on_numbered(frame, parts);
  } else if (!frame.response && (frame.count & kFlag2) != 0) {
    send_frame(options_.host_service, true, unnumbered(kDisconnectedMode, true));
  }
}

/// Use a frame without a number.
void LlcLink::on_unnumbered(const Frame& frame) {
  const bool flag = (frame.control & kFlag1) != 0;
  const auto control = static_cast<std::uint8_t>(frame.control & ~kFlag1);
  const auto answer = [&](std::uint8_t response, ByteView data = {}) {
    send_frame(options_.host_service, true, unnumbered(response, flag), data);
  };
  switch (control) {
    case kTest:
      if (!frame.response) {
        answer(kTest, frame.data);
      } else if (step_ == Step::Find) {
        start(Step::Identify);
      }
      break;
    case kExchangeId:
      group_ = std::max(group_, NodeIdentity::group_of(frame.data));
      if (!frame.response) {
        answer(kExchangeId, options_.identity.exchange_id(options_.maximum, frame.data));
      } else if (step_ == Step::Identify && options_.identity.is_peer() && !frame.data.empty() &&
                 tries_ < options_.attempts) {
        // Two nodes of type 2.1 need more than one exchange. The host starts
        // the connection when it has all data.
        ++tries_;
        send_frame(options_.host_service, false, unnumbered(kExchangeId, true),
                   options_.identity.exchange_id(options_.maximum, frame.data));
      }
      if (step_ == Step::Identify) {
        // The host is at work. Give it more time to connect.
        tries_ = frame.response ? tries_ : 0;
        start_timer(options_.reply_time * options_.attempts);
      }
      break;
    case kSetBalancedMode:
      answer(kAcknowledge);
      connect();
      break;
    case kDisconnect:
      answer(step_ == Step::Connected ? kAcknowledge : kDisconnectedMode);
      if (step_ == Step::Connected) {
        fail("The host ended the connection.");
      }
      break;
    case kDisconnectedMode:
    case kFrameReject:
      if (step_ == Step::Connected) {
        fail("The host ended the connection.");
      }
      break;
    default: break;
  }
}

/// Use a frame with data, or a frame that only tells the state of the host.
void LlcLink::on_numbered(const Frame& frame, std::vector<Bytes>& parts) {
  const bool flag = (frame.count & kFlag2) != 0;
  const bool has_data = (frame.control & 1) == 0;
  const std::size_t waiting = window_.size();
  if (!window_.acknowledge(frame.count >> 1)) {
    // The two control fields, the counts of this side, and the cause.
    send_frame(options_.host_service, true, unnumbered(kFrameReject, flag),
               Bytes{frame.control, frame.count, static_cast<std::uint8_t>(window_.number(window_.sent()) << 1),
                     static_cast<std::uint8_t>(window_.expected() << 1), kBadCount});
    fail("The host sent an incorrect frame number.");
    return;
  }
  if (window_.size() < waiting && !checks_) {
    tries_ = 0;
    start_timer(window_.sent() > 0 ? options_.reply_time : options_.idle_time);
  }
  bool again = false;
  if (has_data) {
    if (window_.accept(frame.control >> 1)) {
      parts.emplace_back(frame.data.begin(), frame.data.end());
      rejected_ = false;
      owes_answer_ = true;
    } else if (!rejected_) {
      // One request for the missing frames is sufficient.
      rejected_ = true;
      send_supervisory(kReject, true, flag && !frame.response);
      return;
    }
  } else {
    host_busy_ = frame.control == kNotReady;
    again = frame.control == kReject;
  }
  if (frame.response && flag && checks_) {
    // The answer to the poll. The host does not have the other frames.
    checks_ = false;
    tries_ = 0;
    again = true;
    start_timer(options_.idle_time);
  } else if (!frame.response && flag) {
    send_supervisory(kReady, true, true);
  }
  if (again) {
    window_.send_again();
  }
}

/// Do the work that the time starts.
void LlcLink::on_time(Clock::time_point now) {
  if (now < deadline_) {
    return;
  }
  if (tries_ >= options_.attempts) {
    fail(step_ == Step::Find ? "The host is not on the local network." : "The host does not answer.");
  } else if (step_ != Step::Connected) {
    ask();
  } else {
    // Ask for the state of the host. The answer tells which frames it has.
    ++tries_;
    checks_ = true;
    send_supervisory(kReady, false, true);
    start_timer(options_.reply_time);
  }
}

void LlcLink::send(Bytes part) {
  window_.push(std::move(part));
  if (state() == LinkState::Open) {
    transmit();
  }
}

/// Send the frames that the host accepts now.
void LlcLink::transmit() {
  if (host_busy_ || checks_) {
    return;
  }
  const int count = std::min(static_cast<int>(window_.size()), options_.window);
  if (window_.sent() == 0 && count > 0) {
    tries_ = 0;
    start_timer(options_.reply_time);
  }
  for (int i = window_.next(); i < count; ++i) {
    send_frame(options_.host_service, false,
               Bytes{static_cast<std::uint8_t>(window_.number(i) << 1), static_cast<std::uint8_t>(window_.expected() << 1)},
               window_.data(i));
    owes_answer_ = false;
  }
  window_.set_sent(std::max(count, window_.next()));
}

/// Send a frame that tells the state of this side.
/// @param control   The type of the frame.
/// @param response  True for a response.
/// @param flag      The poll or final bit.
void LlcLink::send_supervisory(std::uint8_t control, bool response, bool flag) {
  send_frame(options_.host_service, response,
             Bytes{control, static_cast<std::uint8_t>(window_.expected() << 1 | (flag ? kFlag2 : 0))});
  owes_answer_ = false;
}

/// Send a frame.
/// @param service   The service access point of the host.
/// @param response  True for a response.
/// @param control   The control field.
/// @param data      The information.
void LlcLink::send_frame(std::uint8_t service, bool response, ByteView control, ByteView data) {
  const MacAddress own = port_->address();
  Bytes frame(options_.host.begin(), options_.host.end());
  append(frame, own);
  append16(frame, static_cast<int>(2 + control.size() + data.size()));
  frame.push_back(service);
  frame.push_back(static_cast<std::uint8_t>(options_.service | (response ? kResponse : 0)));
  append(frame, control);
  append(frame, data);
  frame.resize(std::max(frame.size(), kMinimumFrame));
  port_->send(frame);
}

}  // namespace openpcomm::sna
