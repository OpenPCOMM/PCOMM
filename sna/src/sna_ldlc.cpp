// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_ldlc.h"

#include <algorithm>
#include <utility>

#include "openpcomm/sna_bind.h"

namespace openpcomm::sna {

namespace {

// The control fields. The bit X'10' asks for an answer, or tells that the
// frame is one.
constexpr std::uint8_t kFlag = 0x10, kResponse = 0x01;
constexpr std::uint8_t kDisconnect = 0x43, kDisconnectedMode = 0x0f, kExchangeId = 0xaf, kTest = 0xe3, kPacket = 0x03;
constexpr std::size_t kHeader = 3;

// A packet for the link itself: function routing to the address 1, and the
// two functions at the end of the exchange.
const Bytes kFunctionHeader{0xa6, 0x10, 0x00, 0x01, 0xff, 0x00};
constexpr std::uint8_t kExchangeDone = 0x03, kExchangeConfirmed = 0x04;
constexpr std::uint8_t kFunctionRouting = 0xa0, kRoutingMode = 0xe0;

// The vectors of the exchange.
constexpr std::uint8_t kError = 0x22, kServiceField = 0x80, kControlFlows = 0x81;
constexpr std::uint8_t kControlPointName = 0xf4;
constexpr std::size_t kMaximumAt = 21, kExchangeState = 9;

/// Return the text of a code in an exchange of the host.
std::string hex(std::uint32_t value) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out;
  for (int shift = 28; shift >= 0; shift -= 4) {
    out += kDigits[value >> shift & 15];
  }
  return out;
}

/// Return the vectors of an identification with the format 3.
ByteView vectors_of(ByteView data) {
  constexpr std::size_t kLength = 18;
  const std::size_t at = data.size() > kLength ? kLength + data[kLength] : data.size();
  return data.subspan(std::min(at, data.size()));
}

}  // namespace

std::vector<int> LdlcLink::ports() {
  return {kFirstPort, kFirstPort + 1, kFirstPort + 2, kFirstPort + 3, kFirstPort + 4};
}

LdlcLink::LdlcLink(std::unique_ptr<DatagramPort> port, Options options)
    : port_(std::move(port)), options_(std::move(options)) {
  NodeIdentity& identity = options_.identity;
  identity.balanced = identity.tells_end = true;
  // The start of the exchange must have the number of the connection. Zero
  // lets the host select it.
  append_vector(identity.start_vectors, VectorForm::KeyFirst, vector::kGroupDescriptor,
                Bytes{0x05, 0x80, 0x00, 0x00, 0x00});
  // The link does not repeat lost data, and carries only the packets of
  // High-Performance Routing. The control points also use them.
  Bytes data{0xf8, 0x00, 0x01, kLinkLabel};
  append_vector(data, VectorForm::LengthFirst, kServiceField, Bytes{options_.packet_service});
  Bytes flows;
  append16(flows, static_cast<int>(options_.maximum));
  append32(flows, static_cast<std::uint32_t>(kPathSwitchTime.count()));
  flows.push_back(0x00);
  append32(flows, options_.instance);
  append32(flows, options_.instance);
  append(flows, Bytes{0x01, kControlEndpoint, 0x01, kRouteEndpoint});
  append_vector(data, VectorForm::LengthFirst, kControlFlows, flows);
  append_vector(identity.proceed_vectors, VectorForm::KeyFirst, vector::kHprCapabilities, data);
}

void LdlcLink::open() {
  close();
  received_.clear();
  partner_ = {};
  sent_end_ = tests_ = false;
  tries_ = 0;
  deadline_ = {};
  port_->open();
  set_state(LinkState::Connecting);
}

void LdlcLink::close() {
  if (state() == LinkState::Open) {
    send_frame(kDisconnect, false);
  }
  port_->close();
  set_state(LinkState::Closed);
}

/// Release the port and tell the error.
void LdlcLink::fail(const std::string& error) {
  port_->close();
  set_state(LinkState::Failed, error);
}

/// Send a frame of the link.
void LdlcLink::send_frame(std::uint8_t control, bool response, ByteView data) {
  Bytes out{options_.service, static_cast<std::uint8_t>(options_.service | (response ? kResponse : 0)),
            static_cast<std::uint8_t>(control | kFlag)};
  append(out, data);
  port_->send(kFirstPort, out);
}

/// Send the identification of this node.
/// @param received  The one of the other node, or nothing.
void LdlcLink::send_exchange(bool response, ByteView received) {
  sent_end_ = NodeIdentity::is_complete(received);
  send_frame(kExchangeId, response, options_.identity.exchange_id(options_.maximum, received));
}

void LdlcLink::send(Priority priority, ByteView packet) {
  if (state() != LinkState::Open) {
    return;
  }
  Bytes out{partner_service_, options_.packet_service, kPacket};
  append(out, packet);
  port_->send(kFirstPort + 4 - static_cast<int>(priority), out);
}

std::vector<Bytes> LdlcLink::poll() {
  std::vector<Bytes> packets;
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return packets;
  }
  for (const DatagramPort::Datagram& datagram : port_->poll()) {
    receive(datagram.data, packets);
    if (state() == LinkState::Failed) {
      return packets;
    }
  }
  if (port_->state() == LinkState::Failed) {
    fail(port_->error());
  } else if (port_->state() == LinkState::Open) {
    on_time(options_.now());
  }
  return packets;
}

/// Use a frame.
/// @param packets  Gets a packet of the network layer.
void LdlcLink::receive(ByteView frame, std::vector<Bytes>& packets) {
  if (frame.size() < kHeader) {
    return;
  }
  const ByteView data = frame.subspan(kHeader);
  if (frame[2] == kPacket) {
    if (data.empty() || (data[0] & kRoutingMode) != kFunctionRouting) {
      if (state() == LinkState::Open) {
        packets.emplace_back(data.begin(), data.end());
      }
      return;
    }
    // The host tells that the exchange is complete. The answer can be lost,
    // thus it can tell this again.
    if (data.size() > kFunctionHeader.size() && data[kFunctionHeader.size()] == kExchangeDone && sent_end_) {
      Bytes out{partner_service_, options_.packet_service, kPacket};
      append(out, kFunctionHeader);
      out.push_back(kExchangeConfirmed);
      port_->send(kFirstPort, out);
      if (state() == LinkState::Connecting) {
        opened_ = options_.now();
        tries_ = 0;
        tests_ = false;
        start_timer(options_.idle_time);
        set_state(LinkState::Open);
      }
    }
    return;
  }
  const bool response = (frame[1] & kResponse) != 0;
  switch (frame[2] & ~kFlag) {
    case kTest:
      if (!response) {
        send_frame(kTest, true, data);
      } else if (std::exchange(tests_, false)) {
        tries_ = 0;
        start_timer(options_.idle_time);
      }
      break;
    case kExchangeId: on_exchange(response, data); break;
    case kDisconnect:
      send_frame(kDisconnectedMode, true);
      fail("The host ended the connection.");
      break;
    case kDisconnectedMode: fail("The host refused the connection."); break;
    default: break;
  }
}

/// Use an identification of the other node.
void LdlcLink::on_exchange(bool response, ByteView data) {
  if (state() == LinkState::Open) {
    // The host starts again if the identification is not an old one.
    constexpr int kStarts = 2;
    const bool starts = data.size() > kExchangeState && (data[kExchangeState] >> 2 & 3) == kStarts;
    if (response) {
      return;
    }
    if (starts && options_.now() - opened_ > options_.reply_time) {
      set_state(LinkState::Connecting);
      tries_ = 0;
    } else {
      send_exchange(true, data);
      return;
    }
  }
  if (data.empty()) {
    // The host does not want to start the exchange. This node does it.
    if (!response) {
      send_exchange(true, received_);
    }
    return;
  }
  if (!learn_partner(data)) {
    return;
  }
  const bool done = sent_end_ && NodeIdentity::is_complete(data);
  received_.assign(data.begin(), data.end());
  if (!response) {
    send_exchange(true, data);
  } else if (!done) {
    send_exchange(false, data);
  }
  tries_ = 0;
  start_timer(options_.reply_time);
}

/// Read the identification of the other node.
/// @return False if the link cannot operate. The state is then Failed.
bool LdlcLink::learn_partner(ByteView data) {
  constexpr std::size_t kSenseAt = 3;
  const ByteView vectors = vectors_of(data);
  if (const auto error = find_vector(vectors, VectorForm::KeyFirst, kError)) {
    if (error->size() >= kSenseAt + 4) {
      fail("The host refused the identification of this node (sense " + hex(read32(*error, kSenseAt)) + ").");
    } else {
      fail("The host refused the identification of this node.");
    }
    return false;
  }
  if (const auto name = find_vector(vectors, VectorForm::KeyFirst, vector::kNetworkName);
      name && !name->empty() && (*name)[0] == kControlPointName) {
    partner_.control_point = from_ebcdic(name->subspan(1));
  }
  partner_.group = NodeIdentity::group_of(data);
  if (data.size() > kExchangeState && (data[kExchangeState] >> 2 & 3) != 1) {
    return true;  // The other data is not in the first message.
  }
  const auto fields = find_vector(vectors, VectorForm::KeyFirst, vector::kHprCapabilities);
  constexpr std::uint8_t kNecessary = 0x38;
  if (!fields || fields->size() < 3 || ((*fields)[0] & kNecessary) != kNecessary ||
      fields->size() < std::size_t{3} + (*fields)[2]) {
    fail("The host does not use High-Performance Routing for this connection.");
    return false;
  }
  const std::size_t label = (*fields)[2];
  const ByteView bytes = fields->subspan(3, label), more = fields->subspan(3 + label);
  partner_.label.assign(bytes.begin(), bytes.end());
  if (const auto service = find_vector(more, VectorForm::LengthFirst, kServiceField); service && !service->empty()) {
    partner_service_ = (*service)[0];
  }
  partner_.maximum = std::min<std::size_t>(options_.maximum, static_cast<std::size_t>(read16(data, kMaximumAt)));
  constexpr std::size_t kInstances = 7, kNames = 15;
  const auto flows = find_vector(more, VectorForm::LengthFirst, kControlFlows);
  if (!flows || flows->size() <= kNames || flows->size() <= kNames + 1 + (*flows)[kNames]) {
    fail("The host does not use High-Performance Routing for this connection.");
    return false;
  }
  partner_.return_maximum = std::min<std::size_t>(options_.maximum, static_cast<std::size_t>(read16(*flows, 0)));
  partner_.control_instance = read32(*flows, kInstances);
  partner_.route_instance = read32(*flows, kInstances + 4);
  const std::size_t control = (*flows)[kNames];
  const ByteView first = flows->subspan(kNames + 1, control), rest = flows->subspan(kNames + 1 + control);
  const ByteView second = rest.subspan(1, std::min<std::size_t>(rest[0], rest.size() - 1));
  partner_.control_endpoint.assign(first.begin(), first.end());
  partner_.route_endpoint.assign(second.begin(), second.end());
  return true;
}

/// Do the work that the time starts.
void LdlcLink::on_time(Clock::time_point now) {
  if (now < deadline_) {
    return;
  }
  if (tries_ >= options_.attempts) {
    fail(state() == LinkState::Open ? "The host does not answer." : "The host did not answer.");
    return;
  }
  ++tries_;
  if (state() == LinkState::Open) {
    tests_ = true;
    send_frame(kTest, false);
  } else {
    send_exchange(false, received_);
  }
  start_timer(options_.reply_time);
}

}  // namespace openpcomm::sna
