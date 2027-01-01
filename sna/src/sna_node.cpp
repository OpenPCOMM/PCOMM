// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_node.h"

#include <algorithm>
#include <utility>

#include "request_codes.h"

namespace openpcomm::sna {

namespace {

/// Return the code of a network service, or zero if the data is too short.
std::uint32_t service_code(ByteView data) {
  return data.size() < 3 ? 0 : static_cast<std::uint32_t>(data[0] << 16 | data[1] << 8 | data[2]);
}

/// Start a request of a network service.
Bytes service(std::uint32_t code) {
  return {static_cast<std::uint8_t>(code >> 16), static_cast<std::uint8_t>(code >> 8), static_cast<std::uint8_t>(code)};
}

/// Return the name of the application from a BIND, in EBCDIC.
Bytes application_name(ByteView request) {
  constexpr std::size_t kCryptography = 26;
  if (request.size() <= kCryptography) {
    return {};
  }
  // The field with the options of the cryptography has a length of its own.
  const std::size_t at = kCryptography + 1 + (request[kCryptography] & 0x0f);
  if (request.size() <= at || request.size() < at + 1 + request[at]) {
    return {};
  }
  const ByteView name = request.subspan(at + 1, request[at]);
  return {name.begin(), name.end()};
}

// The types of an UNBIND.
constexpr std::uint8_t kLinkLost = 0x08, kControlPointGone = 0x0a;

}  // namespace

void LogicalUnit::send_unit(Unit unit) {
  if (node_ != nullptr) {
    node_->send(unit);
  }
}

// ---------------------------------------------------------------------------
// The dependent unit

void DependentLu::set_user(LuUser* user) {
  if (user_ == user) {
    return;
  }
  const bool was_on = user_ != nullptr;
  user_ = user;
  if (!active_) {
    return;
  }
  if (was_on != has_user()) {
    notify();
  }
  if (!has_user() && session_) {
    // Ask the control point to end the session of the application, in active,
    // starting and waiting condition, and for the two roles of this unit.
    Bytes data = service(code::kTerminateSelf);
    append(data, Bytes{0x44, 0xf3, 0x00});
    send_service(std::move(data), true);
  }
  if (has_user()) {
    user_->on_active(true);
  }
}

/// Tell the control point if this unit has a user.
void DependentLu::notify() {
  Bytes data = service(code::kNotify);
  append(data, Bytes{0x0c, 0x06, static_cast<std::uint8_t>(has_user() ? 0x03 : 0x01), 0x00, 0x01, 0x00,
                     static_cast<std::uint8_t>(session_ ? 1 : 0), 0x00});
  send_service(std::move(data), true);
}

void DependentLu::send_control_text(ByteView text) {
  if (active_) {
    send_service({text.begin(), text.end()}, false);
  }
}

/// Send a request on the session with the control point.
/// @param data       The request.
/// @param formatted  True for a network service, and false for text.
void DependentLu::send_service(Bytes data, bool formatted) {
  Unit unit = make_request({address(), 0}, Category::Data, std::move(data));
  unit.formatted = formatted;
  unit.sequence = ++control_number_;
  send_unit(std::move(unit));
}

void DependentLu::hold_application(bool hold) {
  held_ = hold;
  if (!hold && std::exchange(refused_while_held_, false) && session_) {
    session_->send_status(kPresentationSpaceLost);
  }
}

LuStatus DependentLu::status() const {
  LuStatus out;
  out.address = address();
  out.active = active_;
  out.in_use = has_user();
  out.bound = session_.has_value();
  if (session_) {
    out.type = session_->parameters().type;
    out.application = application_;
  }
  return out;
}

/// Send the response to a request, if the request permits it.
void DependentLu::answer(const Unit& request, std::uint32_t cause) {
  if (cause == kNoSense ? request.wants_response() : request.permits_response()) {
    send_unit(request.make_response(cause));
  }
}

void DependentLu::receive(const Unit& unit) {
  const std::uint8_t request = unit.data.empty() ? 0 : unit.data[0];
  if (unit.address.partner == 0) {
    on_control_session(unit);
  } else if (!unit.response && unit.category == Category::Session && request == code::kBind) {
    on_bind(unit);
  } else if (!session_ || unit.address != session_address_) {
    if (!unit.response) {
      answer(unit, active_ ? kNoSession : kLuNotActive);
    }
  } else if (!unit.response && unit.category == Category::Session && request == code::kUnbind) {
    answer(unit);
    end_session(unit.data.size() > 1 ? unit.data[1] : 1);
  } else {
    session_->receive(unit);
  }
}

/// Use a message of the control point.
void DependentLu::on_control_session(const Unit& unit) {
  if (unit.response) {
    return;
  }
  if (unit.category == Category::Session) {
    const std::uint8_t request = unit.data.empty() ? 0 : unit.data[0];
    if (request == code::kActivateLu) {
      end_session(kControlPointGone);
      active_ = true;
      control_number_ = 0;
      // The largest request has 256 bytes, and the host can send text at each
      // time. Then follows the condition of the secondary unit.
      Unit response = unit.make_response();
      const std::uint8_t type = unit.data.size() > 1 ? unit.data[1] : 1;
      const std::uint8_t profiles = unit.data.size() > 2 ? unit.data[2] : 1;
      response.data = {code::kActivateLu, type, profiles, 0x00, 0x85, 0x80, 0x00, 0x00, 0x0c, 0x06,
                       static_cast<std::uint8_t>(has_user() ? 0x03 : 0x01), 0x00, 0x01, 0x00, 0x00, 0x00};
      send_unit(std::move(response));
      if (has_user()) {
        user_->on_active(true);
      }
    } else if (request == code::kDeactivateLu) {
      answer(unit, active_ ? kNoSense : kLuNotActive);
      reset();
    } else {
      answer(unit, kNotSupported);
    }
  } else if (!active_) {
    answer(unit, kLuNotActive);
  } else if (unit.category != Category::Data) {
    answer(unit, kNotSupported);
  } else if (unit.formatted) {
    on_service(unit);
  } else if (!has_user()) {
    answer(unit, kDisconnectedWillNotify);
  } else if (session_ && !held_) {
    answer(unit, kLuBusy);
  } else {
    answer(unit);
    user_->on_control_text(unit.data);
  }
}

/// Use a network service of the control point.
void DependentLu::on_service(const Unit& unit) {
  switch (service_code(unit.data)) {
    case code::kNotify:
    case code::kProcedureError: answer(unit); break;
    default: answer(unit, kNotSupported); break;
  }
}

/// Start a session with an application.
void DependentLu::on_bind(const Unit& unit) {
  BindParameters parameters;
  std::uint32_t cause = kNoSense;
  if (!active_) {
    cause = kLuNotActive;
  } else if (!has_user()) {
    cause = kDisconnectedWillNotify;
  } else if (session_) {
    cause = unit.address == session_address_ ? kFunctionActive : kSessionLimit;
  } else {
    cause = parameters.read(unit.data);
    if (cause == kNoSense && !user_->accepts(parameters.type)) {
      cause = kInvalidSessionParameters;
    }
  }
  if (cause != kNoSense) {
    answer(unit, cause);
    return;
  }
  session_address_ = unit.address;
  application_ = application_name(unit.data);
  held_ = refused_while_held_ = false;
  session_.emplace(session_address_, parameters, static_cast<HalfSessionUser&>(*this));
  Unit response = unit.make_response();
  response.data = parameters.answer(unit.data);
  send_unit(std::move(response));
  user_->on_bind(unit.data);
}

/// Remove the session with the application.
/// @param type  The type of the end, as in an UNBIND.
void DependentLu::end_session(std::uint8_t type) {
  if (session_) {
    session_.reset();
    application_.clear();
    held_ = refused_while_held_ = false;
    if (has_user()) {
      user_->on_unbind(type);
    }
  }
}

void DependentLu::reset() {
  end_session(kLinkLost);
  if (std::exchange(active_, false) && has_user()) {
    user_->on_active(false);
  }
}

void DependentLu::on_chain(const Chain& chain) {
  if (!has_user() || held_) {
    refused_while_held_ = held_;
    session_->answer(chain.id, has_user() ? kLuBusy : kComponentDisconnected);
  } else {
    user_->on_chain(chain);
  }
}

bool DependentLu::on_bid() { return has_user() && !held_ && user_->on_bid(); }

void DependentLu::on_refused(std::uint32_t sense) {
  if (has_user()) {
    user_->on_refused(sense);
  }
}

// ---------------------------------------------------------------------------
// The node

Node::Node(std::unique_ptr<DataLink> link) : link_(std::move(link)) {}

Node::~Node() { link_->close(); }

void Node::open() {
  if (link_->state() == LinkState::Closed || link_->state() == LinkState::Failed) {
    link_->open();
  }
}

void Node::close() {
  link_->close();
  reset();
}

DependentLu& Node::unit(std::uint8_t address) {
  std::unique_ptr<DependentLu>& unit = units_[address];
  if (!unit) {
    unit = std::make_unique<DependentLu>(address);
    unit->node_ = this;
  }
  return *unit;
}

/// Go to the state before the activation.
void Node::reset() {
  active_ = false;
  path_.reset();
  for (const auto& [address, unit] : units_) {
    unit->reset();
  }
}

void Node::run() {
  const bool was_open = link_->state() == LinkState::Open;
  for (const Bytes& part : link_->poll()) {
    if (trace_) {
      trace_(false, part);
    }
    const PathControl::Received received = path_.join(part);
    if (received.unit) {
      receive(*received.unit);
    }
  }
  if (was_open && link_->state() != LinkState::Open) {
    reset();
  }
}

void Node::send(const Unit& unit) {
  for (Bytes& part : PathControl::split(unit, link_->maximum())) {
    if (trace_) {
      trace_(true, part);
    }
    link_->send(std::move(part));
  }
}

/// Send a negative response, if the message permits it.
void Node::refuse(const Unit& unit, std::uint32_t cause) {
  if (!unit.response && unit.permits_response()) {
    send(unit.make_response(cause));
  }
}

void Node::receive(const Unit& unit) {
  if (unit.address.local == 0) {
    on_physical_unit(unit);
  } else if (!active_) {
    refuse(unit, kUnitNotActive);
  } else if (const auto found = units_.find(unit.address.local); found != units_.end()) {
    found->second->receive(unit);
  } else if (unit.address.partner == 0) {
    // The host activates each unit of its definition. Keep the ones without
    // a user, thus the user can start a session at a later time.
    this->unit(unit.address.local).receive(unit);
  } else {
    refuse(unit, kUnknownDestination);
  }
}

/// Use a message for the physical unit.
void Node::on_physical_unit(const Unit& unit) {
  if (unit.response) {
    return;
  }
  const std::uint8_t request = unit.data.empty() ? 0 : unit.data[0];
  if (unit.category == Category::Session && request == code::kActivatePu) {
    reset();
    active_ = true;
    Unit response = unit.make_response();
    // The type of the activation, and a module name of eight spaces.
    response.data = {code::kActivatePu, static_cast<std::uint8_t>(unit.data.size() > 1 ? unit.data[1] & 0x0f : 1)};
    response.data.insert(response.data.end(), 8, 0x40);
    send(response);
  } else if (!active_) {
    refuse(unit, kUnitNotActive);
  } else if (unit.category == Category::Session && request == code::kDeactivatePu) {
    send(unit.make_response());
    reset();
  } else {
    refuse(unit, kNotSupported);
  }
}

bool Node::in_use() const {
  return std::ranges::any_of(units_, [](const auto& item) { return item.second->has_user(); });
}

Node::Status Node::status() const {
  Status out;
  out.link = link_->state();
  out.error = link_->error();
  out.active = active_;
  for (const auto& [address, unit] : units_) {
    out.units.push_back(unit->status());
  }
  return out;
}

}  // namespace openpcomm::sna
