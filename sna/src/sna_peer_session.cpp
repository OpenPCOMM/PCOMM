// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_peer_session.h"

#include <algorithm>
#include <utility>

#include "request_codes.h"

namespace openpcomm::sna {

namespace {

constexpr std::uint8_t kAttachType = 5, kErrorType = 7;
constexpr std::uint16_t kPrimaryBracket = 0x8000, kBracketNumber = 0x7fff;
constexpr int kMoreFollows = 0x8000;
constexpr std::size_t kLengthSize = 2, kRecordHeader = 4, kErrorHeader = 7;
// The causes that only LU 6.2 uses.
constexpr std::uint32_t kErrorFollows = 0x08460000, kBidRejectReadyFollows = 0x08140000, kStopRequested = 0x088b0000,
                        kUnknownProgram = 0x10086021;

/// Return the header that starts a conversation (FMH-5). It is a basic
/// conversation without a confirmation.
/// @param program  The name of the program of the partner.
Bytes attach_header(ByteView program) {
  Bytes out{0, kAttachType, 0x02, 0xff, 0x00, 0x03, 0xd0, 0x00, 0x00, static_cast<std::uint8_t>(program.size())};
  append(out, program);
  out[0] = static_cast<std::uint8_t>(out.size());
  return out;
}

/// Return the header that describes an error (FMH-7).
Bytes error_header(std::uint32_t cause) {
  Bytes out{kErrorHeader, kErrorType};
  append32(out, cause);
  out.push_back(0);
  return out;
}

/// Return the name of the program from an FMH-5.
ByteView program_name(ByteView header) {
  constexpr std::size_t kFixedLength = 5;
  const std::size_t at = header.size() > kFixedLength ? kFixedLength + 1 + header[kFixedLength] : header.size();
  if (at >= header.size()) {
    return {};
  }
  return header.subspan(at + 1, std::min<std::size_t>(header[at], header.size() - at - 1));
}

}  // namespace

Bytes make_record(int id, ByteView data) {
  Bytes out;
  append16(out, static_cast<int>(data.size() + kRecordHeader));
  append16(out, id);
  append(out, data);
  return out;
}

PeerSession::PeerSession(SessionAddress address, PeerBind parameters, bool primary, PeerSessionUser& user)
    : address_(address),
      parameters_(std::move(parameters)),
      primary_(primary),
      user_(user),
      longest_(primary ? parameters_.receive_size : parameters_.send_size),
      phase_(primary ? Phase::Send : Phase::Receive),
      bracket_(kPrimaryBracket) {
  const int to_secondary = parameters_.primary_window, to_primary = parameters_.secondary_window;
  pacer_.start(parameters_.adaptive, primary ? to_secondary : to_primary, primary ? to_primary : to_secondary);
}

// ---------------------------------------------------------------------------
// From this side

void PeerSession::begin() {
  if (queue_.empty()) {
    // The session has no work. End the first bracket.
    send_status(After::End);
    phase_ = Phase::Between;
  }
  next();
}

void PeerSession::send(Message message) {
  queue_.push_back(std::move(message));
  if (!receives_) {
    next();
  }
}

/// Send the next message, if the state of the session permits it.
void PeerSession::next() {
  while (!queue_.empty() && !waits_ && !bid_ && !(phase_ == Phase::Between && (stopped_ || refused_ || bid_lost_))) {
    if (phase_ == Phase::Receive) {
      if (attached_ && !in_chain_ && !signaled_) {
        // Ask the partner for the turn.
        Bytes data{code::kSignal};
        append32(data, 0x00010001);
        Unit unit = make_request(address_, Category::DataFlow, std::move(data));
        unit.expedited = true;
        unit.sequence = bracket_;
        user_.transmit(std::move(unit));
        signaled_ = true;
      }
      return;
    }
    Message message = std::move(queue_.front());
    queue_.pop_front();
    const bool begin = phase_ == Phase::Between;
    const Bytes header = attached_ ? Bytes{} : attach_header(message.program);
    if (!attached_ || message.sender != nullptr) {
      program_ = message.sender;
    }
    attached_ = true;
    const After after = message.after;
    const Bytes data = std::move(message.data);
    if (begin && !primary_) {
      message.data = data;
      bid_ = std::move(message);
      waits_ = after == After::End;
    }
    phase_ = after == After::GiveTurn ? Phase::Receive : phase_ == Phase::Between ? Phase::Send : phase_;
    send_chain(header, data, after, begin);
    if (after == After::End && !waits_) {
      finish(kNoSense);
    }
  }
}

/// Send a chain of data.
/// @param header  An FM header, or nothing.
/// @param data    The records.
/// @param after   What the partner does after the chain.
/// @param begin   True if the chain starts a bracket.
void PeerSession::send_chain(ByteView header, ByteView data, After after, bool begin) {
  Bytes all(header.begin(), header.end());
  append(all, data);
  const bool end = after == After::End;
  const bool bid = begin && !primary_;
  std::size_t at = 0;
  do {
    const std::size_t length = std::min(longest_, all.size() - at);
    const auto start = all.begin() + static_cast<std::ptrdiff_t>(at);
    Unit unit = make_request(address_, Category::Data, Bytes(start, start + static_cast<std::ptrdiff_t>(length)));
    unit.first = at == 0;
    at += length;
    unit.last = at == all.size();
    unit.formatted = unit.first && !header.empty();
    unit.begin_bracket = unit.first && begin;
    unit.conditional_end = unit.last && end;
    unit.change_direction = unit.last && !end;
    // A side that only asks for the session waits for the answer.
    unit.queued = bid;
    unit.exception = !(unit.last && waits_);
    queue(std::move(unit));
  } while (at < all.size());
}

/// Send the command that only has indicators (LUSTAT).
/// @param after  The indicator that it has.
void PeerSession::send_status(After after) {
  Bytes data{code::kUnitStatus};
  append32(data, code::kNoOperation);
  Unit unit = make_request(address_, Category::DataFlow, std::move(data));
  unit.exception = true;
  unit.conditional_end = after == After::End;
  unit.change_direction = after == After::GiveTurn;
  queue(std::move(unit));
}

/// Number a request, and send it when the pacing permits it.
void PeerSession::queue(Unit unit) {
  unit.sequence = ++send_number_;
  if (unit.begin_bracket) {
    bracket_ = static_cast<std::uint16_t>((unit.sequence & kBracketNumber) | (primary_ ? kPrimaryBracket : 0));
  }
  output_.push_back(std::move(unit));
  flush();
}

/// Send the requests that the pacing permits. Only data has pacing.
void PeerSession::flush() {
  while (!output_.empty() && (output_.front().category != Category::Data || pacer_.may_send())) {
    Unit unit = std::move(output_.front());
    output_.pop_front();
    if (unit.category == Category::Data) {
      pacer_.on_send(unit);
    }
    user_.transmit(std::move(unit));
  }
}

/// Send the response to a request.
/// @param cause  The sense data of an error, or kNoSense.
void PeerSession::respond(const Unit& request, std::uint32_t cause) {
  if (cause == kNoSense ? !request.wants_response() : !request.permits_response()) {
    return;
  }
  Unit unit = request.make_response(cause);
  if (!request.expedited) {
    // The number is the one of the bracket, and not the one of the request.
    unit.sequence = bracket_;
  }
  user_.transmit(std::move(unit));
}

/// Put the message of a refused bid in the queue again.
void PeerSession::send_bid_again() {
  if (bid_) {
    queue_.push_front(std::move(*bid_));
    bid_.reset();
  }
  waits_ = false;
}

/// End the bracket.
/// @param cause  The sense data of an error, or kNoSense.
void PeerSession::finish(std::uint32_t cause) {
  phase_ = Phase::Between;
  attached_ = signaled_ = waits_ = false;
  bid_.reset();
  error_ = refusal_ = kNoSense;
  if (Program* const program = std::exchange(program_, nullptr)) {
    program->on_end(*this, cause);
  }
}

void PeerSession::stop(std::uint32_t cause) {
  // The user of each message that waits must also get the cause.
  for (const Message& message : std::exchange(queue_, {})) {
    if (message.sender != nullptr && message.sender != program_) {
      message.sender->on_end(*this, cause);
    }
  }
  finish(cause);
}

// ---------------------------------------------------------------------------
// From the partner

void PeerSession::receive(const Unit& unit) {
  receives_ = true;
  if (unit.response) {
    on_response(unit);
  } else {
    if (unit.pacing) {
      user_.transmit(pacer_.permit(unit));
    }
    if (unit.category == Category::DataFlow) {
      on_data_flow(unit);
    } else if (unit.category == Category::Data) {
      on_data(unit);
    } else {
      respond(unit, kNotSupported);
    }
  }
  receives_ = false;
  next();
}

/// Use a response: pacing, or the answer to a bid or to the end of a bracket.
void PeerSession::on_response(const Unit& unit) {
  if (unit.pacing) {
    if (const auto answer = pacer_.on_response(unit)) {
      user_.transmit(*answer);
    }
    flush();
  }
  if (!unit.permits_response() || unit.expedited) {
    return;
  }
  const std::uint32_t cause = unit.exception ? unit.sense.value_or(kNotSupported) : kNoSense;
  const std::uint32_t kind = cause & 0xffff0000;
  if (kind == kBracketBidReject || kind == kBidRejectReadyFollows || kind == kStopRequested) {
    refused_ = kind == kBidRejectReadyFollows;
    stopped_ = stopped_ || kind == kStopRequested;
    if (std::exchange(bid_lost_, false) || !bid_) {
      return;
    }
    // The other side has the session now. Try again when it is free.
    send_bid_again();
    phase_ = Phase::Between;
    attached_ = false;
    program_ = nullptr;
    return;
  }
  bid_.reset();
  if (waits_) {
    finish(cause);
  }
}

/// Use a command of the data flow control.
void PeerSession::on_data_flow(const Unit& unit) {
  switch (unit.data.empty() ? 0 : unit.data[0]) {
    case code::kSignal:
      respond(unit);
      if (phase_ == Phase::Send && attached_ && queue_.empty()) {
        send_status(After::GiveTurn);
        phase_ = Phase::Receive;
      }
      break;
    case code::kStopBrackets:
      respond(unit);
      if (!std::exchange(stopped_, true)) {
        // The partner ends the session after this answer.
        Unit answer = make_request(address_, Category::DataFlow, {code::kStopBrackets});
        answer.definite2 = answer.exception = true;
        queue(std::move(answer));
      }
      break;
    case code::kReadyToReceive:
      respond(unit);
      refused_ = false;
      break;
    case code::kUnitStatus: on_data(unit); break;
    default: respond(unit, kNotSupported); break;
  }
}

/// Use the start of a bracket.
/// @return False if this side refuses it.
bool PeerSession::on_begin_bracket(const Unit& unit) {
  if (phase_ != Phase::Between) {
    if (primary_ || !bid_) {
      respond(unit, kBracketBidReject);
      return false;
    }
    // The two sides started, and the partner wins.
    send_bid_again();
    bid_lost_ = true;
    program_ = nullptr;
  }
  phase_ = Phase::Receive;
  attached_ = false;
  bracket_ = static_cast<std::uint16_t>((unit.sequence & kBracketNumber) | (primary_ ? 0 : kPrimaryBracket));
  return true;
}

/// Use data, or the command that only has indicators.
void PeerSession::on_data(const Unit& unit) {
  if (unit.begin_bracket && !on_begin_bracket(unit)) {
    purge_ = !unit.last;
    return;
  }
  if (purge_) {
    purge_ = !unit.last;
    return;
  }
  if (phase_ != Phase::Receive) {
    // The other side can send late data after the end of a bracket.
    respond(unit, phase_ == Phase::Between ? kBracketError : kDirectionError);
    return;
  }
  // The answer of the partner also accepts a bid.
  bid_.reset();
  in_chain_ = !unit.last;
  if (unit.first) {
    input_.clear();
    record_.clear();
  }
  if (unit.category == Category::Data && refusal_ == kNoSense) {
    ByteView data = unit.data;
    if (unit.formatted) {
      on_header(data);
    }
    if (refusal_ != kNoSense) {
      respond(unit, kErrorFollows);
    } else if (error_ == kNoSense) {
      append(input_, data);
      read_records();
    }
  }
  if (unit.last) {
    on_chain_end(unit);
  }
}

/// Use the FM header at the start of some data, and remove it.
void PeerSession::on_header(ByteView& data) {
  const std::size_t length = data.size() < 2 ? 0 : std::min<std::size_t>(data[0], data.size());
  const ByteView header = data.first(length);
  data = data.subspan(length);
  const int type = length < 2 ? 0 : header[1] & 0x7f;
  if (type == kAttachType && length > kErrorHeader) {
    const bool has_parameters = (header[4] & 0x08) != 0;
    if (has_parameters && data.size() >= kLengthSize) {
      data = data.subspan(std::min<std::size_t>(static_cast<std::size_t>(read16(data, 0)), data.size()));
    }
    attached_ = true;
    program_ = user_.on_attach(*this, program_name(header));
    refusal_ = program_ == nullptr ? kUnknownProgram : kNoSense;
  } else if (type == kErrorType && length >= kErrorHeader) {
    error_ = read32(header, 2);
  } else {
    refusal_ = kNotSupported;
  }
}

/// Give the complete records to the program.
void PeerSession::read_records() {
  std::size_t at = 0;
  while (input_.size() - at >= kLengthSize) {
    const int field = read16(input_, at);
    const auto length = static_cast<std::size_t>(field & ~kMoreFollows);
    if (length < kLengthSize) {
      input_.clear();
      return;
    }
    if (input_.size() - at < length) {
      break;
    }
    append(record_, ByteView(input_).subspan(at + kLengthSize, length - kLengthSize));
    at += length;
    if ((field & kMoreFollows) == 0) {
      const Bytes record = std::exchange(record_, {});
      if (program_ != nullptr && record.size() >= kLengthSize) {
        program_->on_record(*this, read16(record, 0), ByteView(record).subspan(kLengthSize));
      }
    }
  }
  input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(at));
}

/// Do the work at the end of a chain: the response, the turn and the end.
void PeerSession::on_chain_end(const Unit& last) {
  const bool ends = last.conditional_end;
  if (refusal_ != kNoSense) {
    // The partner has the negative response. It now gets the cause, if the
    // bracket is open.
    if (ends && !(last.definite2 && !last.exception)) {
      finish(refusal_);
      return;
    }
    const Bytes header = error_header(std::exchange(refusal_, kNoSense));
    phase_ = Phase::Send;
    waits_ = true;
    send_chain(header, {}, After::End, false);
    return;
  }
  respond(last);
  if (ends) {
    finish(error_);
  } else if (last.change_direction) {
    phase_ = Phase::Send;
    signaled_ = false;
    if (program_ != nullptr && queue_.empty()) {
      program_->on_turn(*this);
    }
  }
}

}  // namespace openpcomm::sna
