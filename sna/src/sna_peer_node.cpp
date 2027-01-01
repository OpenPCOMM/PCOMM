// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_peer_node.h"

#include <algorithm>
#include <utility>

#include "request_codes.h"

namespace openpcomm::sna {

namespace {

// The program that agrees on the number of sessions, and its record.
const Bytes kLimitsProgram{0x06, 0xf1};
constexpr int kLimitsRecord = 0x1210;
// The positions in the record, after its identifier.
constexpr std::size_t kService = 0, kAction = 2, kLimit = 5, kModeLength = 12;
constexpr std::uint8_t kAsk = 0x02, kAccepted = 0x0a;

constexpr std::uint8_t kSessionFailure = 0xfe, kCleanup = 0x0f;
// The cause when the link stops.
constexpr std::uint32_t kLinkFailure = 0x80020000;

/// Return true if the session has a fixed function and priority.
bool is_service_mode(const std::string& mode) { return mode == kServiceMode || mode.starts_with("CPSV"); }

}  // namespace

PeerNode::PeerNode(std::unique_ptr<Carrier> carrier, Options options, PeerNodeUser& user)
    : carrier_(std::move(carrier)), options_(std::move(options)), user_(user) {}

/// Return the longest request unit for a new session.
std::size_t PeerNode::longest() const { return std::min(options_.longest, carrier_->maximum()); }

void PeerNode::close() {
  drop_sessions(kLinkFailure);
  carrier_->close();
}

void PeerNode::run() {
  ended_.clear();
  const bool was_open = carrier_->state() == LinkState::Open;
  for (const Unit& unit : carrier_->poll()) {
    receive(unit);
  }
  if (was_open && carrier_->state() != LinkState::Open) {
    drop_sessions(kLinkFailure);
  }
}

void PeerNode::drop_sessions(std::uint32_t cause) {
  for (const auto& [address, started] : std::exchange(started_, {})) {
    user_.on_session_end(nullptr, started.bind.mode, cause);
  }
  for (auto& [address, session] : std::exchange(sessions_, {})) {
    session->stop(cause);
    user_.on_session_end(session.get(), session->parameters().mode, cause);
    ended_.push_back(std::move(session));
  }
}

// ---------------------------------------------------------------------------
// From this side

void PeerNode::send(const std::string& mode, PeerSession::Message message) {
  for (const auto& [address, session] : sessions_) {
    if (session->primary() && session->parameters().mode == mode) {
      session->send(std::move(message));
      return;
    }
  }
  for (auto& [address, started] : started_) {
    if (started.bind.mode == mode) {
      started.messages.push_back(std::move(message));
      return;
    }
  }
  PeerBind bind;
  bind.primary = options_.name;
  bind.secondary = options_.partner;
  bind.mode = mode;
  // The sessions of the nodes have the highest priority, and a special
  // class of service.
  bind.network_priority = is_service_mode(mode);
  bind.class_of_service = bind.network_priority ? mode : "#CONNECT";
  bind.procedure = ProcedureId::make(options_.name);
  bind.adaptive = options_.adaptive;
  bind.send_size = bind.receive_size = longest();
  const SessionAddress address = carrier_->new_address();
  Started& started = started_[address];
  started.bind = bind;
  started.messages.push_back(std::move(message));
  Unit unit = make_request(address, Category::Session, bind.encode());
  unit.sequence = 1;
  carrier_->send(unit);
}

void PeerNode::set_limits(const std::string& mode, int count, int winners) {
  Bytes data{kAsk, 0x00, 0x00, 0x00, 0x00};
  append16(data, count);
  append16(data, winners);
  append16(data, count - winners);
  data.push_back(0x00);
  data.push_back(static_cast<std::uint8_t>(mode.size()));
  append(data, to_ebcdic(mode));
  asks_limits_ = true;
  limit_ = 0;
  send(kServiceMode, {kLimitsProgram, make_record(kLimitsRecord, data), PeerSession::After::GiveTurn, this});
}

/// End a session, or refuse a BIND.
/// @param cause  The sense data of an error, or kNoSense.
void PeerNode::send_unbind(SessionAddress address, const PeerBind& bind, std::uint32_t cause) {
  Bytes data{code::kUnbind, cause == kNoSense ? kCleanup : kSessionFailure};
  append32(data, cause);
  Bytes sense;
  append32(sense, cause);
  append_vector(data, VectorForm::KeyFirst, vector::kSenseData, sense);
  append_vector(data, VectorForm::KeyFirst, vector::kProcedure, bind.procedure.encode());
  carrier_->send(make_request(address, Category::Session, std::move(data)));
}

// ---------------------------------------------------------------------------
// From the partner

void PeerNode::receive(const Unit& unit) {
  const int request = unit.category == Category::Session && !unit.data.empty() ? unit.data[0] : 0;
  if (const auto found = sessions_.find(unit.address); found != sessions_.end() && request != code::kUnbind) {
    found->second->receive(unit);
  } else if (started_.contains(unit.address) && unit.response) {
    on_bind_response(unit);
  } else if (request == code::kUnbind && !unit.response && (found != sessions_.end() || started_.contains(unit.address))) {
    on_unbind(unit);
  } else if (request == code::kBind && !unit.response && PeerBind::decode(unit.data)) {
    on_bind(unit);
  } else {
    user_.on_other_unit(unit);
  }
}

/// Use a BIND of the partner.
void PeerNode::on_bind(const Unit& unit) {
  PeerBind bind = *PeerBind::decode(unit.data);
  if (bind.secondary != options_.name) {
    send_unbind(unit.address, bind, kUnknownLu);
    return;
  }
  bind.adaptive = bind.adaptive && options_.adaptive;
  // The length zero is no limit.
  const auto limit = [&](std::size_t size) { return size == 0 ? longest() : std::min(size, longest()); };
  bind.send_size = limit(bind.send_size);
  bind.receive_size = limit(bind.receive_size);
  Unit response = unit.make_response();
  response.data = bind.encode_response(unit.data);
  carrier_->send(response);
  PeerSessionUser& user = *this;
  sessions_[unit.address] = std::make_unique<PeerSession>(unit.address, std::move(bind), false, user);
}

/// Use the response to a BIND of this side.
void PeerNode::on_bind_response(const Unit& unit) {
  const auto found = started_.find(unit.address);
  Started started = std::move(found->second);
  started_.erase(found);
  const std::optional<PeerBind> result = unit.exception ? std::nullopt : PeerBind::decode(unit.data);
  if (!result) {
    const std::uint32_t cause = unit.sense.value_or(kInvalidSessionParameters);
    if (!unit.exception) {
      send_unbind(unit.address, started.bind, cause);
    }
    carrier_->release(unit.address);
    user_.on_session_end(nullptr, started.bind.mode, cause);
    return;
  }
  started.bind.adaptive = result->adaptive;
  started.bind.primary_window = result->primary_window;
  started.bind.secondary_window = result->secondary_window;
  started.bind.send_size = result->send_size;
  started.bind.receive_size = result->receive_size;
  PeerSessionUser& user = *this;
  auto& session = sessions_[unit.address] =
      std::make_unique<PeerSession>(unit.address, std::move(started.bind), true, user);
  // The session starts in the first bracket of this side.
  for (PeerSession::Message& message : started.messages) {
    session->add(std::move(message));
  }
  session->begin();
}

/// Use an UNBIND of the partner. It is also the negative answer to a BIND.
void PeerNode::on_unbind(const Unit& unit) {
  carrier_->send(unit.make_response());
  constexpr std::size_t kSenseAt = 2;
  const bool failure = unit.data.size() >= kSenseAt + 4 && unit.data[1] == kSessionFailure;
  const std::uint32_t cause = failure ? read32(unit.data, kSenseAt) : static_cast<std::uint32_t>(kNoSense);
  carrier_->release(unit.address);
  if (const auto found = sessions_.find(unit.address); found != sessions_.end()) {
    std::unique_ptr<PeerSession> session = std::move(found->second);
    sessions_.erase(found);
    session->stop(cause);
    user_.on_session_end(session.get(), session->parameters().mode, cause);
    ended_.push_back(std::move(session));
  } else {
    const std::string mode = started_[unit.address].bind.mode;
    started_.erase(unit.address);
    user_.on_session_end(nullptr, mode, cause);
  }
}

// ---------------------------------------------------------------------------
// The number of sessions

Program* PeerNode::on_attach(PeerSession& session, ByteView name) {
  return std::ranges::equal(name, kLimitsProgram) ? this : user_.on_attach(session, name);
}

/// Use the request of the partner for the number of sessions, or its answer.
void PeerNode::on_record(PeerSession& session, int id, ByteView data) {
  if (id != kLimitsRecord || data.size() <= kModeLength) {
    return;
  }
  if ((data[kService] & 0x0f) == kAsk) {
    // This node accepts each number, because the host selects it.
    Bytes answer(data.begin(), data.end());
    answer[kService] = kAccepted;
    session.send({{}, make_record(kLimitsRecord, answer), PeerSession::After::End, nullptr});
  } else {
    const bool accepted = (data[kService] & 0x0f) == kAccepted && data[kAction] == 0;
    limit_ = accepted ? read16(data, kLimit) & 0x7fff : 0;
  }
}

void PeerNode::on_end(PeerSession&, std::uint32_t cause) {
  if (std::exchange(asks_limits_, false)) {
    user_.on_limits(cause == kNoSense ? limit_ : 0);
  }
}

}  // namespace openpcomm::sna
