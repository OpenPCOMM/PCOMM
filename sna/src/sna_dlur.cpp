// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_dlur.h"

#include <algorithm>
#include <utility>

#include "request_codes.h"

namespace openpcomm::sna {

namespace {

// The programs that tell the functions of a control point, and that use the
// messages between the requester and the server.
const Bytes kFunctionsProgram{0x22, 0xf0, 0xf0, 0xf1}, kServerProgram{0x22, 0xf0, 0xf0, 0xf6};
constexpr int kFunctionsRecord = 0x12c1, kMessageRecord = 0x1500;
constexpr std::uint8_t kUnitName = 0xf3;

/// Return the record with the functions of this end node.
Bytes functions_record() {
  // No topology. The other fields are the fixed values of an end node.
  return make_record(kFunctionsRecord, Bytes{0x00, 0x00, 0x00, 0x00, 0x80, 0x80, 0x00, 0x00});
}

/// Return the last part of a complete name.
std::string short_name(const std::string& name) { return name.substr(name.find('.') + 1); }

}  // namespace

// ---------------------------------------------------------------------------
// The control points

bool ControlPoint::is_program(ByteView name) { return std::ranges::equal(name, kFunctionsProgram); }

void ControlPoint::start(PeerNode& node) {
  node.send(kControlMode, {kFunctionsProgram, functions_record(), PeerSession::After::GiveTurn, this});
}

void ControlPoint::on_record(PeerSession& session, int id, ByteView) {
  if (id != kFunctionsRecord) {
    return;
  }
  if (!session.primary()) {
    session.send({{}, functions_record(), PeerSession::After::End, nullptr});
  }
  ready_ = ready_ || session.primary();
}

// ---------------------------------------------------------------------------
// The link

DlurLink::DlurLink(std::unique_ptr<Carrier> carrier, Options options)
    : options_(std::move(options)),
      node_(std::move(carrier), {options_.name, options_.server, true, 1024, options_.control_sessions}, *this) {}

void DlurLink::open() {
  asked_control_ = asked_server_ = false;
  control_point_.reset();
  set_state(LinkState::Connecting);
  node_.open();
}

void DlurLink::close() {
  node_.close();
  applications_.clear();
  names_.clear();
  parts_.clear();
  set_state(LinkState::Closed);
}

std::vector<Bytes> DlurLink::poll() {
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return {};
  }
  node_.run();
  const Carrier& carrier = node_.carrier();
  if (carrier.state() == LinkState::Failed) {
    set_state(LinkState::Failed, carrier.error());
  } else if (carrier.state() == LinkState::Connecting && asked_control_) {
    // The host starts the connection again.
    applications_.clear();
    asked_control_ = asked_server_ = false;
    control_point_.reset();
    set_state(LinkState::Connecting);
  } else if (carrier.state() == LinkState::Open) {
    if (!std::exchange(asked_control_, true) && options_.control_sessions) {
      control_point_.start(node_);
    }
    if (!asked_server_ && (control_point_.ready() || !options_.control_sessions)) {
      asked_server_ = true;
      request_activation();
    }
  }
  return std::exchange(parts_, {});
}

void DlurLink::on_session_end(const PeerSession* session, const std::string& mode, std::uint32_t) {
  // The session that the server started is also necessary.
  if (state() == LinkState::Connecting || state() == LinkState::Open) {
    set_state(LinkState::Failed, mode == kControlMode ? "The session with the control point of the host ended."
                                 : session == nullptr ? "The host refused the DLUR session."
                                                      : "The host ended the DLUR session.");
  }
}

Program* DlurLink::on_attach(PeerSession&, ByteView name) {
  if (ControlPoint::is_program(name)) {
    return &control_point_;
  }
  return std::ranges::equal(name, kServerProgram) ? this : nullptr;
}

// ---------------------------------------------------------------------------
// The messages of the control point of the host

/// Ask the server to activate this node (REQACTPU).
void DlurLink::request_activation() {
  procedure_ = ProcedureId::make(options_.name);
  Unit unit = make_request({}, Category::Data, {0x41, 0x02, 0x3e, 0x00, 0x00, 0x10});
  unit.formatted = true;
  unit.sequence = 1;
  send_to_server(path_.split(unit, kNoLimit)[0], true);
}

/// Send a message to the server in a record.
/// @param part   The message with its header (FID2).
/// @param first  True to add the description of this node.
void DlurLink::send_to_server(ByteView part, bool first) {
  Bytes data;
  append16(data, static_cast<int>(part.size() + 2));
  append(data, part);
  append_vector(data, VectorForm::LengthFirst, vector::kProcedure, procedure_.encode());
  if (first) {
    // An end node that is a requester of release 1. It uses the names of the
    // units, and the two sides can end their sessions without an error.
    append_vector(data, VectorForm::LengthFirst, vector::kRequesterCapabilities,
                  Bytes{0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00});
    // The unit is a part of this node, and has the numbers of its definition.
    Bytes group, numbers;
    append_vector(group, VectorForm::LengthFirst, 0x91, to_ebcdic("INTPU"));
    append32(numbers, options_.identity.value());
    append_vector(group, VectorForm::LengthFirst, 0x92, numbers);
    append_vector(group, VectorForm::LengthFirst, 0x93, to_ebcdic(options_.name));
    append_vector(data, VectorForm::LengthFirst, vector::kGroupDescriptor, group);
  }
  node_.send(kServerMode, {kServerProgram, make_record(kMessageRecord, data), PeerSession::After::End, nullptr});
}

void DlurLink::on_record(PeerSession&, int id, ByteView data) {
  constexpr std::size_t kLength = 2;
  if (id != kMessageRecord || data.size() < kLength) {
    return;
  }
  const auto length = static_cast<std::size_t>(read16(data, 0));
  if (length < kLength || length > data.size()) {
    return;
  }
  const ByteView part = data.subspan(kLength, length - kLength), vectors = data.subspan(length);
  const auto unit = PathControl2().join(part).unit;
  if (!unit) {
    return;
  }
  const int request = unit->category == Category::Session && !unit->data.empty() ? unit->data[0] : 0;
  if (unit->address.local == 0 && unit->response && unit->exception) {
    set_state(LinkState::Failed, "The host refused the activation of the node. Check the block and node numbers.");
    return;
  }
  if (!unit->response && request == code::kActivatePu) {
    // The server can also start the activation, with its own identifier.
    if (const auto procedure = find_vector(vectors, VectorForm::LengthFirst, vector::kProcedure)) {
      procedure_ = ProcedureId::decode(*procedure).value_or(procedure_);
    }
    set_state(LinkState::Open);
  } else if (!unit->response && request == code::kActivateLu) {
    learn_name(*unit, vectors);
  }
  parts_.emplace_back(part.begin(), part.end());
}

/// Keep the name of a unit. The sessions of the applications use the name.
/// @param unit     The activation (ACTLU). It can have the name.
/// @param vectors  The vectors after the message. They can also have it.
void DlurLink::learn_name(const Unit& unit, ByteView vectors) {
  constexpr std::size_t kFixedPart = 3;
  const ByteView data = unit.data;
  const ByteView own = data.subspan(std::min(kFixedPart, data.size()));
  for (const auto& found : {find_vector(own, VectorForm::KeyFirst, vector::kNetworkName),
                            find_vector(vectors, VectorForm::LengthFirst, vector::kNetworkName)}) {
    if (found && !found->empty() && (*found)[0] == kUnitName) {
      names_[from_ebcdic(found->subspan(1))] = unit.address.local;
      return;
    }
  }
}

// ---------------------------------------------------------------------------
// The sessions of the applications

/// Give a message to the node.
/// @param address  The address in the node.
void DlurLink::give(Unit unit, SessionAddress address) {
  // The header has the destination first, and that is the unit of the node.
  unit.address = {address.partner, address.local, address.assigned_by_other};
  parts_.push_back(path_.split(unit, kNoLimit)[0]);
}

/// Use the start of a session (BIND).
void DlurLink::start_application(const Unit& unit) {
  const std::string name = PeerBind::secondary_name(unit.data);
  const auto found = std::ranges::find_if(
      names_, [&](const auto& item) { return item.first == name || short_name(item.first) == short_name(name); });
  const std::optional<ProcedureId> procedure = PeerBind::procedure_of(unit.data);
  std::uint8_t partner = 0;
  const auto used = [&](std::uint8_t number) {
    return std::ranges::any_of(applications_, [&](const Application& item) { return item.unit.partner == number; });
  };
  do {
    ++partner;
  } while (used(partner) && partner < 0xff);
  if (found == names_.end() || used(partner)) {
    node_.carrier().send(procedure ? make_request(unit.address, Category::Session, make_unbind(*procedure, kUnknownLu))
                                   : unit.make_response(kUnknownLu));
    return;
  }
  applications_.push_back({unit.address, {found->second, partner}, procedure});
  give(unit, applications_.back().unit);
}

void DlurLink::on_other_unit(const Unit& unit) {
  const int request = unit.category == Category::Session && !unit.data.empty() ? unit.data[0] : 0;
  const auto found = std::ranges::find(applications_, unit.address, &Application::path);
  if (found != applications_.end()) {
    give(unit, found->unit);
    if (!unit.response && request == code::kUnbind) {
      found->ends = true;
    } else if (unit.response && request == code::kUnbind) {
      end_application(found);
    }
  } else if (!unit.response && request == code::kBind) {
    start_application(unit);
  } else if (!unit.response && unit.permits_response()) {
    node_.carrier().send(unit.make_response(kNoSession));
  }
}

/// Forget a session.
void DlurLink::end_application(std::vector<Application>::iterator item) {
  node_.carrier().release(item->path);
  applications_.erase(item);
}

void DlurLink::send(Bytes part) {
  auto unit = path_.join(part).unit;
  if (!unit) {
    return;
  }
  // The header has the address of the destination first.
  const SessionAddress address{unit->address.partner, unit->address.local, unit->address.assigned_by_other};
  if (address.partner == 0) {
    send_to_server(part, false);
    return;
  }
  const auto found = std::ranges::find(applications_, address, &Application::unit);
  if (found == applications_.end()) {
    return;
  }
  const int request = unit->category == Category::Session && !unit->data.empty() ? unit->data[0] : 0;
  const bool refuses = unit->response && unit->exception && request == code::kBind;
  const bool ends = refuses || (unit->response && request == code::kUnbind && found->ends);
  if (refuses && found->procedure) {
    // The negative answer to an extended BIND is an UNBIND.
    *unit = make_request({}, Category::Session, make_unbind(*found->procedure, unit->sense.value_or(kNotSupported)));
  }
  unit->address = found->path;
  node_.carrier().send(*unit);
  if (ends) {
    end_application(found);
  }
}

}  // namespace openpcomm::sna
