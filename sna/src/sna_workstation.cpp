// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_workstation.h"

#include <algorithm>
#include <utility>

#include "openpcomm/sna_unit.h"
#include "request_codes.h"

namespace openpcomm::sna {

namespace {

// The name of the program of the host for workstation controllers.
const Bytes kHostProgram{0x30, 0xf0, 0xf6, 0xf6};
// The number of the sessions: one for the controller, and the others for
// the devices. The host starts these.
constexpr int kSessions = 57;
constexpr std::size_t kLongest = 1024;

// The network management vectors (GA27-3136).
constexpr int kAskProducts = 0x8090, kTellProducts = 0x0090;
constexpr std::uint8_t kProductSet = 0x10, kProduct = 0x11, kAddressList = 0x04, kDevice = 0x82, kAskNode = 0x81,
                       kAskDevices = 0x83;
constexpr std::uint8_t kSolicited = 0x80, kHasAddresses = 0x10;
constexpr std::size_t kNetworkVectorHeader = 8, kVectorHeader = 4;

/// Return the vector that tells the type of a device. The host uses the type
/// for the definition of the device.
/// @param printer  False for a display.
Bytes device_product(bool printer) {
  // An IBM device with its type and model. It has no serial number.
  Bytes hardware{0x12};
  append(hardware, to_ebcdic(printer ? "3812001000000000" : "3179002000000000"));
  Bytes product{0x01};
  append_vector(product, VectorForm::LengthFirst, 0x00, hardware);
  Bytes set{0x00};
  append_vector(set, VectorForm::LengthFirst, kProduct, product);
  Bytes out;
  append_vector(out, VectorForm::LengthFirst, kProductSet, set);
  return out;
}

/// Return the request that carries a network management vector (NMVT).
/// @param flags     The condition of the vector.
/// @param question  The identifier of the question, or zero.
/// @param key       The key of the vector.
/// @param data      The data of the vector.
Bytes network_vector(std::uint8_t flags, int question, int key, ByteView data) {
  Bytes out{0x41, 0x03, 0x8d, 0x00, 0x00};
  append16(out, question & 0x0fff);
  out.push_back(flags);
  append16(out, static_cast<int>(data.size() + kVectorHeader));
  append16(out, key);
  append(out, data);
  return out;
}

/// Return the description of a device.
/// @param address  The local address.
/// @param on       True if the device is on.
/// @param printer  False for a display.
Bytes device_vector(std::uint8_t address, bool on, bool printer) {
  const std::uint8_t number = address & 0x3f;
  Bytes out;
  append_vector(out, VectorForm::LengthFirst, kAddressList, Bytes{0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, number});
  append(out, device_product(printer));
  Bytes state;
  append_vector(state, VectorForm::LengthFirst, 0x10, to_ebcdic(std::to_string(number)));
  append_vector(state, VectorForm::LengthFirst, 0x20, Bytes{static_cast<std::uint8_t>(on ? 0x01 : 0x02)});
  append_vector(state, VectorForm::LengthFirst, 0x30, Bytes{0x01});
  append_vector(out, VectorForm::LengthFirst, kDevice, state);
  return out;
}

/// Return the complete part of a message for the session of the controller.
Bytes controller_part(const Unit& unit) { return PathControl3().split(unit, kLongest)[0]; }

}  // namespace

WorkstationLink::WorkstationLink(std::unique_ptr<Carrier> carrier, Options options)
    : options_(std::move(options)),
      node_(std::move(carrier), {options_.name, options_.partner, false, kLongest, false}, *this) {}

void WorkstationLink::open() {
  asked_ = false;
  parts_.clear();
  set_state(LinkState::Connecting);
  node_.open();
}

void WorkstationLink::close() {
  node_.close();
  devices_.clear();
  parts_.clear();
  set_state(LinkState::Closed);
}

std::vector<Bytes> WorkstationLink::poll() {
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return {};
  }
  node_.run();
  const Carrier& carrier = node_.carrier();
  if (carrier.state() == LinkState::Failed) {
    set_state(LinkState::Failed, carrier.error());
  } else if (carrier.state() == LinkState::Connecting && asked_) {
    // The host starts the connection again.
    set_state(LinkState::Connecting);
    asked_ = false;
  } else if (carrier.state() == LinkState::Open && !asked_) {
    asked_ = true;
    node_.set_limits(options_.mode, kSessions, 1);
  }
  return std::exchange(parts_, {});
}

std::size_t WorkstationLink::maximum() const {
  // The record has a header, and the host permits no parts of it.
  constexpr std::size_t kHeader = 4;
  return std::min(kLongest, node_.carrier().maximum()) - kHeader;
}

void WorkstationLink::on_limits(int count) {
  if (count == 0) {
    set_state(LinkState::Failed, "The host did not accept the LU 6.2 sessions.");
  } else if (state() == LinkState::Connecting) {
    set_state(LinkState::Open);
  }
}

void WorkstationLink::on_session_end(const PeerSession* session, const std::string& mode, std::uint32_t) {
  if (session == nullptr || (session->primary() && mode != kServiceMode)) {
    // The session of the controller must operate. The host can end the one
    // for the number of sessions after its use.
    set_state(LinkState::Failed, session == nullptr ? "The host refused the LU 6.2 session."
                                                    : "The host ended the LU 6.2 session.");
    return;
  }
  for (auto item = devices_.begin(); item != devices_.end();) {
    if (item->second == session) {
      // The node gets the end of the session in the usual form.
      parts_.push_back(controller_part(make_request({item->first, 0}, Category::Session, {code::kDeactivateLu})));
      item = devices_.erase(item);
    } else {
      ++item;
    }
  }
}

/// Refuse a session that is not of the type LU 6.2.
void WorkstationLink::on_other_unit(const Unit& unit) {
  if (!unit.response && unit.permits_response()) {
    node_.carrier().send(unit.make_response(kNoSession));
  }
}

// ---------------------------------------------------------------------------
// The messages in the sessions

/// Return the message that carries a part.
PeerSession::Message WorkstationLink::message(ByteView part) const {
  return {kHostProgram, make_record(record_id_, part), PeerSession::After::End, nullptr};
}

void WorkstationLink::send(Bytes part) {
  const std::uint8_t address = part[1] & 0x7f;
  if (const auto found = devices_.find(address); found != devices_.end()) {
    found->second->send(message(part));
  }
}

/// Send a part in the session of the controller.
void WorkstationLink::send_controller(ByteView part) { node_.send(options_.mode, message(part)); }

void WorkstationLink::on_record(PeerSession& session, int id, ByteView data) {
  if (data.size() < 2 || (data[0] & 0xf0) != 0x30) {
    return;
  }
  record_id_ = id;
  const std::uint8_t address = data[1] & 0x7f;
  if (address == 0) {
    on_controller_part(data);
  } else {
    devices_[address] = &session;
    parts_.emplace_back(data.begin(), data.end());
  }
}

/// Use a message for the controller: the question for its products.
void WorkstationLink::on_controller_part(ByteView part) {
  const auto unit = PathControl3().join(part).unit;
  if (!unit || unit->response) {
    return;
  }
  const ByteView data = unit->data;
  const bool question = data.size() >= kNetworkVectorHeader + kVectorHeader && data[0] == 0x41 && data[1] == 0x03 &&
                        data[2] == 0x8d && read16(data, kNetworkVectorHeader + 2) == kAskProducts;
  if (unit->permits_response() && (!question || unit->wants_response())) {
    send_controller(controller_part(unit->make_response(question ? kNoSense : kNotSupported)));
  }
  if (!question) {
    return;
  }
  const ByteView vectors = data.subspan(kNetworkVectorHeader + kVectorHeader);
  const bool devices = find_vector(vectors, VectorForm::LengthFirst, kAskDevices).has_value();
  if (!devices && !find_vector(vectors, VectorForm::LengthFirst, kAskNode)) {
    return;
  }
  Bytes set{0x00};
  append(set, product_identifier());
  Bytes own;
  append_vector(own, VectorForm::LengthFirst, kProductSet, set);
  std::vector<std::pair<std::uint8_t, Bytes>> answers{{std::uint8_t{0}, own}};
  if (devices) {
    for (const auto& [address, printer] : units_) {
      answers.emplace_back(kHasAddresses, device_vector(address, true, printer));
    }
  }
  for (std::size_t i = 0; i < answers.size(); ++i) {
    // Two bits tell the position of the answer: only, last, first or middle.
    const bool first = i == 0, last = i + 1 == answers.size();
    const int position = first && last ? 0x00 : last ? 0x20 : first ? 0x40 : 0x60;
    const auto flags = static_cast<std::uint8_t>(kSolicited | position | answers[i].first);
    send_products(flags, read16(data, 5), answers[i].second);
  }
}

/// Tell the host the type of the controller or of a device.
/// @param flags     The condition of the vector.
/// @param question  The identifier of the question, or zero.
/// @param data      The data of the vector.
void WorkstationLink::send_products(std::uint8_t flags, int question, ByteView data) {
  Unit unit = make_request({}, Category::Data, network_vector(flags, question, kTellProducts, data));
  unit.formatted = true;
  send_controller(controller_part(unit));
}

void WorkstationLink::on_unit(std::uint8_t address, bool on, bool printer) {
  if (on) {
    units_[address] = printer;
  } else if (const auto found = units_.find(address); found != units_.end()) {
    printer = found->second;
    units_.erase(found);
  }
  if (state() == LinkState::Open) {
    send_products(kHasAddresses, 0, device_vector(address, on, printer));
  }
}

}  // namespace openpcomm::sna
