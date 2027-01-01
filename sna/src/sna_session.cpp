// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_session.h"

#include <algorithm>

#include "request_codes.h"

namespace openpcomm::sna {

namespace {

// A chain that is longer than this is an error of the host.
constexpr std::size_t kMaxChain = 1 << 20;

// The positions in a BIND.
constexpr std::size_t kFormat = 1, kFmProfile = 2, kTsProfile = 3, kSecondaryProtocol = 5, kCommon1 = 6, kCommon2 = 7,
                      kSendWindow = 8, kReceiveWindow = 9, kSendSize = 10, kLuTypeAt = 14, kCompression = 25,
                      kMinimumBind = 15;

/// Return true if a byte has a bit.
constexpr bool has(std::uint8_t byte, int bit) { return (byte & bit) != 0; }

/// Return true if this program has the type of unit with this profile.
/// @param profile  The FM profile, which is also the TS profile.
/// @param type     The type of the unit.
constexpr bool is_supported(int profile, int type) {
  return profile == 3 ? type >= 1 && type <= 3 : profile == 7 && (type == 4 || type == 7);
}

// A 5250 printer must have pacing. This is the largest permitted window.
constexpr std::uint8_t kPrinterWindow = 7;

}  // namespace

// ---------------------------------------------------------------------------
// BIND

std::size_t BindParameters::decode_size(std::uint8_t code) {
  return has(code, 0x80) ? static_cast<std::size_t>(code >> 4) << (code & 0x0f) : 0;
}

std::uint32_t BindParameters::read(ByteView request) {
  if (request.size() < kMinimumBind) {
    return kInvalidSessionParameters;
  }
  const std::uint8_t form = request[kFormat];
  const std::uint8_t kind = request[kLuTypeAt];
  if (form > 1 || request[kFmProfile] != request[kTsProfile] || !is_supported(request[kFmProfile], kind)) {
    return kInvalidSessionParameters;
  }
  type = static_cast<LuType>(kind);
  simple_flow = request[kFmProfile] == 7;
  // A 5250 display has no pacing for the data from the host.
  if (type == LuType::Display5250 && has(request[kReceiveWindow], 0x3f)) {
    return kInvalidSessionParameters;
  }
  negotiable = form == 0;
  extended = has(request[kCommon2], 0x02);

  const std::uint8_t secondary = request[kSecondaryProtocol];
  multiple_chains = has(secondary, 0x80);
  exception = has(secondary, 0x10);
  definite = has(secondary, 0x20) && !exception;
  const bool ends = has(request[4], 0x01) || has(secondary, 0x01);
  brackets = ends || has(request[kCommon1], 0x20);
  flip_flop = (request[kCommon2] >> 6) == 2;
  first_speaker = !has(request[kCommon2], 0x10);
  sends_first = !has(request[kCommon2], 0x01);
  send_window = request[kSendWindow] & 0x3f;
  send_size = decode_size(request[kSendSize]);
  // This program does not have the compression of the data.
  const bool compressed = request.size() > kCompression && (request[kCompression] & 0x03) == 3;
  return compressed && !negotiable ? kInvalidSessionParameters : kNoSense;
}

Bytes BindParameters::answer(ByteView request) const {
  if (!negotiable && !extended) {
    return {code::kBind};
  }
  Bytes out(request.begin(), request.end());
  // Use pacing with a fixed window, and no compression.
  out[kReceiveWindow] &= 0x3f;
  if (type == LuType::Printer5250 && (out[kReceiveWindow] == 0 || out[kReceiveWindow] > kPrinterWindow)) {
    out[kReceiveWindow] = kPrinterWindow;
  }
  if (out.size() > kCompression) {
    out[kCompression] &= 0xfc;
  }
  return out;
}

// ---------------------------------------------------------------------------
// The state

HalfSession::HalfSession(SessionAddress address, const BindParameters& parameters, HalfSessionUser& user)
    : address_(address), parameters_(parameters), user_(user) {
  reset_traffic();
}

/// Go to the state after a BIND or a CLEAR.
void HalfSession::reset_traffic() {
  active_ = parameters_.simple_flow;
  in_bracket_ = bid_accepted_ = purge_ = in_chain_ = started_bracket_ = false;
  const bool takes_turns = parameters_.flip_flop && !parameters_.brackets;
  direction_ = !takes_turns ? Direction::Contention : parameters_.sends_first ? Direction::Send : Direction::Receive;
  receive_number_ = send_number_ = 0;
  chain_.clear();
  pending_.clear();
  held_.clear();
  output_.clear();
  credit_ = parameters_.send_window;
  window_position_ = 0;
}

bool HalfSession::may_send() const {
  if (!active_) {
    return false;
  }
  if (parameters_.brackets && !in_bracket_) {
    return !bid_accepted_;
  }
  return !parameters_.flip_flop || direction_ != Direction::Receive;
}

// ---------------------------------------------------------------------------
// Messages from the host

void HalfSession::receive(const Unit& unit) {
  if (unit.response) {
    on_response(unit);
    return;
  }
  if (!unit.expedited) {
    if (active_ && !parameters_.simple_flow) {
      if (unit.sequence != static_cast<std::uint16_t>(receive_number_ + 1)) {
        respond(unit, kSequenceError);
        return;
      }
      receive_number_ = unit.sequence;
    }
    if (unit.pacing) {
      // The program uses each request at once, thus the window is always open.
      Unit pacing;
      pacing.address = address_;
      pacing.sequence = unit.sequence;
      pacing.response = pacing.pacing = true;
      user_.transmit(std::move(pacing));
    }
  }
  switch (unit.category) {
    case Category::Session: on_session_control(unit); break;
    case Category::DataFlow: on_data_flow(unit); break;
    case Category::Data: on_data(unit); break;
    case Category::Network: respond(unit, kNotSupported); break;
  }
}

/// Use a request that starts or stops the data traffic.
void HalfSession::on_session_control(const Unit& unit) {
  const std::uint8_t request = unit.data.empty() ? 0 : unit.data[0];
  if (request == code::kStartTraffic) {
    respond(unit, active_ ? kNotReset : kNoSense);
    active_ = true;
    send_held();
  } else if (request == code::kClear) {
    reset_traffic();
    respond(unit);
  } else {
    respond(unit, kNotSupported);
  }
}

/// Use a request that controls the flow of the data.
void HalfSession::on_data_flow(const Unit& unit) {
  const std::uint8_t request = unit.data.empty() ? 0 : unit.data[0];
  if (!active_) {
    respond(unit, kTrafficReset);
    return;
  }
  switch (request) {
    case code::kBid: {
      const bool busy = !parameters_.brackets || in_bracket_;
      const bool accepted = !busy && user_.on_bid();
      bid_accepted_ = bid_accepted_ || accepted;
      respond(unit, accepted ? kNoSense : kBracketBidReject | (busy ? 1 : 2));
      break;
    }
    case code::kCancel:
      // The host stops a chain that it did not complete.
      chain_.clear();
      purge_ = in_chain_ = false;
      if (unit.end_bracket) {
        in_bracket_ = false;
        direction_ = Direction::Contention;
      } else if (unit.change_direction) {
        direction_ = Direction::Send;
      }
      respond_in_order(unit);
      break;
    case code::kChase: respond_in_order(unit); break;
    case code::kSignal: {
      respond(unit);
      // The host asks for the direction. A status without a meaning gives it.
      if (unit.data.size() < 5) {
        break;
      }
      const std::uint32_t signal = read32(unit.data, 1);
      if (!user_.on_signal(signal) && signal >> 16 == kWantsTurn >> 16 && in_bracket_ && parameters_.flip_flop && direction_ == Direction::Send) {
        send_status(code::kNoOperation);
      }
      break;
    }
    case code::kShutdown:
      respond(unit);
      send_expedited({code::kShutdownComplete});
      break;
    default: respond(unit, kNotSupported); break;
  }
}

/// Find an error in the form of an element of a chain.
std::uint32_t HalfSession::check_data(const Unit& unit) const {
  if (!active_) {
    return kTrafficReset;
  }
  if (unit.first == in_chain_) {
    return kChainingError;
  }
  if (!unit.first) {
    return kNoSense;
  }
  if (parameters_.brackets) {
    if (unit.begin_bracket && in_bracket_) {
      // The two sides started at the same time.
      return started_bracket_ && parameters_.first_speaker ? kBracketBidReject | 1 : kBracketError;
    }
    if (!unit.begin_bracket && !in_bracket_) {
      return kBracketError;
    }
  }
  if (parameters_.flip_flop && in_bracket_ && direction_ == Direction::Send) {
    return kDirectionError;
  }
  return kNoSense;
}

/// Use an element of a chain of data.
void HalfSession::on_data(const Unit& unit) {
  if (purge_ && !unit.first) {
    purge_ = in_chain_ = !unit.last;
    return;
  }
  std::uint32_t cause = check_data(unit);
  if (cause == kNoSense && chain_.size() + unit.data.size() > kMaxChain) {
    cause = kLengthError;
  }
  if (cause != kNoSense) {
    respond(unit, cause);
    chain_.clear();
    purge_ = in_chain_ = !unit.last;
    return;
  }
  if (unit.first) {
    chain_.clear();
    purge_ = started_bracket_ = false;
    if (unit.begin_bracket) {
      in_bracket_ = true;
      bid_accepted_ = false;
    }
    direction_ = Direction::Receive;
  }
  append(chain_, unit.data);
  in_chain_ = !unit.last;
  // The end of the bracket is known from the first element on, but it
  // applies to the complete chain.
  end_bracket_ = (unit.first ? false : end_bracket_) || unit.end_bracket;
  if (unit.last) {
    complete_chain(unit);
  }
}

/// Give a complete chain to the user.
/// @param last  The last element.
void HalfSession::complete_chain(const Unit& last) {
  if (end_bracket_ && parameters_.brackets) {
    in_bracket_ = false;
    direction_ = Direction::Contention;
  } else if (last.change_direction) {
    direction_ = Direction::Send;
  }
  Chain chain;
  chain.id = next_id_++;
  chain.data = std::move(chain_);
  chain.wants_answer = last.wants_response();
  chain.permits_answer = last.permits_response();
  chain.may_send = may_send();
  chain.end_bracket = end_bracket_;
  chain_.clear();
  pending_.push_back({chain.id, last});
  pending_.back().request.end_bracket = end_bracket_;
  pending_.back().request.data.clear();
  user_.on_chain(chain);
  send_held();
}

void HalfSession::answer(int id, std::uint32_t cause) {
  const auto found = std::ranges::find(pending_, id, &Pending::id);
  if (id == 0 || found == pending_.end()) {
    return;
  }
  // The user completes the chains in their order.
  while (pending_.front().id != id) {
    if (const Unit& request = pending_.front().request; pending_.front().id == 0 || request.wants_response()) {
      respond(request);
    }
    pending_.pop_front();
  }
  const Unit request = std::move(pending_.front().request);
  pending_.pop_front();
  if (cause != kNoSense && request.permits_response()) {
    respond(request, cause);
    if (request.wants_response() && request.end_bracket && parameters_.brackets && !in_bracket_) {
      // The bracket ends only if the response is positive.
      in_bracket_ = true;
      direction_ = Direction::Receive;
    }
  } else if (request.wants_response()) {
    respond(request);
  }
  flush_responses();
}

/// Use the response to a request of this side.
void HalfSession::on_response(const Unit& unit) {
  if (unit.pacing) {
    credit_ += parameters_.send_window;
    flush();
  }
  if (unit.exception && unit.category == Category::Data) {
    if (started_bracket_) {
      in_bracket_ = started_bracket_ = false;
      direction_ = Direction::Contention;
    } else {
      direction_ = Direction::Send;
    }
    user_.on_refused(unit.sense.value_or(kNoSense));
  }
}

// ---------------------------------------------------------------------------
// Messages to the host

/// Send the response to a request now. Nothing goes out if the request does
/// not permit it.
void HalfSession::respond(const Unit& request, std::uint32_t cause) {
  if (cause == kNoSense ? request.wants_response() : request.permits_response()) {
    user_.transmit(request.make_response(cause));
  }
}

/// Send the response to a request after the responses of the requests
/// before it.
void HalfSession::respond_in_order(const Unit& request) {
  pending_.push_back({0, request});
  flush_responses();
}

/// Send the responses that do not wait for the user.
void HalfSession::flush_responses() {
  while (!pending_.empty() && pending_.front().id == 0) {
    respond(pending_.front().request);
    pending_.pop_front();
  }
}

void HalfSession::send(ByteView data) {
  held_.emplace_back(data.begin(), data.end());
  send_held();
}

/// Send the chains that wait, if the host gave the direction.
void HalfSession::send_held() {
  while (!held_.empty() && may_send()) {
    const Bytes data = std::move(held_.front());
    held_.pop_front();
    send_chain(data);
  }
}

/// Send one chain of data, in elements that the host accepts.
/// @param data  The data. It can be empty.
void HalfSession::send_chain(ByteView data) {
  const bool divides = parameters_.multiple_chains && parameters_.send_size != 0;
  const std::size_t size = divides ? parameters_.send_size : std::max<std::size_t>(data.size(), 1);
  const bool starts = parameters_.brackets && !in_bracket_;
  std::size_t at = 0;
  do {
    const std::size_t count = std::min(size, data.size() - at);
    Unit unit;
    unit.address = address_;
    unit.data.assign(data.begin() + static_cast<std::ptrdiff_t>(at), data.begin() + static_cast<std::ptrdiff_t>(at + count));
    unit.first = at == 0;
    at += count;
    unit.last = at == data.size();
    unit.definite1 = parameters_.definite || parameters_.exception;
    unit.exception = unit.definite1 && (parameters_.exception || !unit.last);
    unit.begin_bracket = starts && unit.first;
    unit.change_direction = parameters_.flip_flop && unit.last;
    queue(std::move(unit));
  } while (at < data.size());
  if (starts) {
    in_bracket_ = started_bracket_ = true;
  }
  if (parameters_.flip_flop) {
    direction_ = Direction::Receive;
  }
}

void HalfSession::signal(std::uint32_t signal) {
  if (active_) {
    Bytes data{code::kSignal};
    append32(data, signal);
    send_expedited(std::move(data));
  }
}

void HalfSession::request_shutdown() { send_expedited({code::kRequestShutdown}); }

void HalfSession::send_status(std::uint32_t status) {
  if (!may_send()) {
    return;
  }
  Bytes data{code::kUnitStatus};
  append32(data, status);
  Unit unit = make_request(address_, Category::DataFlow, std::move(data));
  // The status does not start a unit of work.
  const bool alone = parameters_.brackets && !in_bracket_;
  unit.begin_bracket = unit.end_bracket = alone;
  if (!alone && parameters_.flip_flop) {
    unit.change_direction = true;
    direction_ = Direction::Receive;
  }
  queue(std::move(unit));
}

/// Send a request of the data flow control that goes before the data.
void HalfSession::send_expedited(Bytes data) {
  Unit unit = make_request(address_, Category::DataFlow, std::move(data));
  unit.expedited = true;
  unit.sequence = ++expedited_number_;
  user_.transmit(std::move(unit));
}

/// Put a request in the queue for the normal flow.
void HalfSession::queue(Unit unit) {
  unit.sequence = ++send_number_;
  output_.push_back(std::move(unit));
  flush();
}

/// Send the requests that the pacing permits.
void HalfSession::flush() {
  const bool paced = parameters_.send_window != 0;
  while (!output_.empty() && (!paced || credit_ > 0)) {
    Unit unit = std::move(output_.front());
    output_.pop_front();
    if (paced) {
      unit.pacing = window_position_ == 0;
      window_position_ = (window_position_ + 1) % parameters_.send_window;
      --credit_;
    }
    user_.transmit(std::move(unit));
  }
}

}  // namespace openpcomm::sna
