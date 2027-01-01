// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_hpr.h"

#include <algorithm>
#include <random>
#include <utility>

#include "openpcomm/sna_peer_node.h"
#include "request_codes.h"

namespace openpcomm::sna {

namespace {

// The header of the network layer.
constexpr std::uint8_t kModeMask = 0xe0, kLabelRouting = 0xc0, kEndOfLabels = 0xff;
constexpr std::uint8_t kUrgent = 0x08, kSlowdown1 = 0x04, kSlowdown2 = 0x02;

// The header of a message of a session (FID5).
constexpr std::uint8_t kFormat = 0x50, kWholeMessage = 0x0c, kExpedited = 0x01;
constexpr std::size_t kSessionHeader = 12;
constexpr std::uint64_t kSenderSelected = std::uint64_t{1} << 63;

// The variable that finds a route, its vectors, and its bits.
constexpr int kRouteRecord = 0x12ce;
constexpr std::uint8_t kInformation = 0x80, kLabel = 0x26, kInstance = 0x39, kPathLabels = 0x67;
constexpr std::uint8_t kSwitching = 0x83, kReturnLinks = 0x85;
constexpr std::uint8_t kReply = 0x80, kReverse = 0x80, kChangesOrder = 0x40;
constexpr std::size_t kRouteVectors = 16, kInformationVectors = 18;
constexpr std::uint8_t kUnitName = 0xf3, kNodeName = 0xf4;

// The speed that this node tells for an IP network, in Kbps.
constexpr std::uint32_t kCapacity = 10000;
// The time between two tests of an idle transport connection, in seconds.
constexpr std::uint32_t kAliveTime = 1800;
constexpr std::uint32_t kPathFailure = 0x80020000;

/// Return the topics with a fixed use.
Bytes fixed_topic(const char* name) {
  Bytes out{0x00};
  append(out, to_ebcdic(name));
  return out;
}
const char* const kRouteTopic = "RSETUP";

/// Return the data of the vector X'2C' for a session.
Bytes class_of(const PeerBind& bind) {
  Bytes out{static_cast<std::uint8_t>(bind.network_priority ? 0x04 : 0x01),
            static_cast<std::uint8_t>(bind.class_of_service.size())};
  append(out, to_ebcdic(bind.class_of_service));
  return out;
}

/// Return the topic for the sessions of a class of service.
Bytes topic_for(const PeerBind& bind) {
  if (bind.class_of_service == kControlMode) {
    return fixed_topic(kControlMode);
  }
  Bytes out{0x80};
  append_vector(out, VectorForm::LengthFirst, vector::kClassOfService, class_of(bind));
  return out;
}

/// Return the priority of the packets for a topic.
Priority priority_of(ByteView topic) {
  constexpr std::size_t kFlags = 3;
  if (topic.size() <= kFlags || (topic[0] & 0x80) == 0 || (topic[kFlags] & 0x04) != 0) {
    return Priority::Network;
  }
  return static_cast<Priority>(topic[kFlags] & 3);
}

/// Return the labels in the data of a vector X'67', without the first one.
/// The first one is for the link that the sender itself selects.
Bytes labels_after_first(ByteView path) {
  Bytes out;
  constexpr std::size_t kEntryHeader = 2;
  for (std::size_t at = 0; at < path.size();) {
    const std::size_t length = path[at];
    if (length <= kEntryHeader || at + length > path.size()) {
      break;
    }
    if (at != 0) {
      append(out, path.subspan(at + kEntryHeader, length - kEntryHeader));
    }
    at += length;
  }
  return out;
}

/// Return the data of a vector X'67' with one label.
Bytes path_with(ByteView label) {
  Bytes out{static_cast<std::uint8_t>(label.size() + 2), 0x00};
  append(out, label);
  return out;
}

/// Return the vector X'46' for a link.
/// @param group  The number of the link.
/// @param node   The name of the node at its end.
Bytes link_to(int group, const std::string& node) {
  Bytes identifier{static_cast<std::uint8_t>(group), static_cast<std::uint8_t>(node.size())};
  append(identifier, to_ebcdic(node));
  identifier.push_back(0x21);  // The link and the node use HPR.
  Bytes fields, out;
  append_vector(fields, VectorForm::LengthFirst, 0x80, identifier);
  append_vector(out, VectorForm::LengthFirst, vector::kGroupDescriptor, fields);
  return out;
}

/// Return a name as the data of a vector X'0E'.
Bytes typed_name(std::uint8_t type, const std::string& name) {
  Bytes out{type};
  append(out, to_ebcdic(name));
  return out;
}

/// Return the information about a route in one direction.
/// @param vectors  The vectors of the variable.
std::optional<ByteView> find_information(ByteView vectors, bool reverse) {
  while (vectors.size() > 2 && vectors[0] >= 2 && vectors[0] <= vectors.size()) {
    const ByteView data = vectors.subspan(2, vectors[0] - std::size_t{2});
    if (vectors[1] == kInformation && data.size() > kInformationVectors && ((data[0] & kReverse) != 0) == reverse) {
      return data;
    }
    vectors = vectors.subspan(vectors[0]);
  }
  return std::nullopt;
}

/// Return the code of a session control request or response, or zero.
int request_of(const Unit& unit) { return unit.category == Category::Session && !unit.data.empty() ? unit.data[0] : 0; }

/// Write a message with its header.
/// @param address  The session address, with the bit that tells who selected it.
Bytes encode_message(const Unit& unit, std::uint64_t address) {
  Bytes out{static_cast<std::uint8_t>(kFormat | kWholeMessage | (unit.expedited ? kExpedited : 0)), 0x00};
  append16(out, unit.sequence);
  append32(out, static_cast<std::uint32_t>(address >> 32));
  append32(out, static_cast<std::uint32_t>(address));
  append(out, unit.encode());
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// The header of the network layer

Bytes NetworkPacket::encode() const {
  Bytes out{static_cast<std::uint8_t>(kLabelRouting | static_cast<int>(priority) << 1),
            static_cast<std::uint8_t>(urgent ? kUrgent : 0)};
  append(out, labels);
  out.push_back(kEndOfLabels);
  out.push_back(0x00);
  append(out, data);
  return out;
}

std::optional<NetworkPacket> NetworkPacket::decode(ByteView bytes) {
  constexpr std::size_t kLabels = 2;
  if (bytes.size() < kLabels || (bytes[0] & kModeMask) != kLabelRouting) {
    return std::nullopt;
  }
  const ByteView rest = bytes.subspan(kLabels);
  const auto end = static_cast<std::size_t>(std::ranges::find(rest, kEndOfLabels) - rest.begin());
  if (end + 2 > rest.size()) {
    return std::nullopt;
  }
  NetworkPacket out;
  out.priority = static_cast<Priority>(bytes[0] >> 1 & 3);
  out.urgent = (bytes[1] & kUrgent) != 0;
  out.slowdown = (bytes[1] & kSlowdown2) != 0   ? rtp::Rate::Action::Slowdown2
                 : (bytes[1] & kSlowdown1) != 0 ? rtp::Rate::Action::Slowdown1
                                                : rtp::Rate::Action::Normal;
  const ByteView labels = rest.first(end), data = rest.subspan(end + 2);
  out.labels.assign(labels.begin(), labels.end());
  out.data.assign(data.begin(), data.end());
  return out;
}

// ---------------------------------------------------------------------------
// The connection

namespace {

/// Give the settings a new number for this start of the program.
LdlcLink::Options with_instance(LdlcLink::Options options) {
  if (options.instance == 0) {
    options.instance = std::random_device{}();
  }
  return options;
}

}  // namespace

HprCarrier::HprCarrier(std::unique_ptr<DatagramPort> port, LdlcLink::Options options)
    : link_(std::move(port), with_instance(std::move(options))) {
  // The numbers of the connections must be different after a new start.
  last_number_ = std::uint64_t{link_.options().instance & 0x3fffffff} << 32;
}

void HprCarrier::open() {
  reset();
  link_.open();
  set_state(link_.state(), link_.error());
}

void HprCarrier::close() {
  link_.close();
  reset();
  set_state(LinkState::Closed);
}

/// Forget all connections and sessions.
void HprCarrier::reset() {
  sessions_.clear();
  paths_.clear();
}

std::vector<Unit> HprCarrier::poll() {
  std::vector<Unit> out;
  const std::vector<Bytes> packets = link_.poll();
  if (link_.state() != state()) {
    reset();
    set_state(link_.state(), link_.error());
    // The node with the higher name starts the connection for the routes.
    if (state() == LinkState::Open &&
        to_ebcdic(link_.options().identity.control_point) > to_ebcdic(link_.partner().control_point)) {
      route_path().connection.start();
    }
  }
  for (const Bytes& bytes : packets) {
    if (const auto packet = NetworkPacket::decode(bytes)) {
      receive(*packet, out);
    }
  }
  flush();
  for (auto path = paths_.begin(); path != paths_.end();) {
    const auto next = std::next(path);
    if (path->connection.failed() || path->connection.ended()) {
      drop_path(*path, out);
    }
    path = next;
  }
  return out;
}

/// Send the packets that can go now.
void HprCarrier::flush() {
  for (Path& path : paths_) {
    for (auto& packet : path.connection.poll(now())) {
      const Priority priority = priority_of(path.topic);
      link_.send(priority, NetworkPacket{priority, packet.urgent, {}, path.labels, std::move(packet.data)}.encode());
    }
  }
}

/// Remove a connection that ended, and its sessions.
/// @param units  Gets the end of each session.
void HprCarrier::drop_path(Path& path, std::vector<Unit>& units) {
  for (auto item = sessions_.begin(); item != sessions_.end();) {
    if (item->second.path == &path) {
      units.push_back(make_request(item->first, Category::Session, make_unbind({}, kPathFailure)));
      item = sessions_.erase(item);
    } else {
      ++item;
    }
  }
  paths_.remove_if([&](const Path& item) { return &item == &path; });
}

/// Return the route to a part of the next node.
/// @param endpoint  The label of the part.
/// @param instance  The number of its last start.
HprCarrier::Route HprCarrier::own_route(const Bytes& endpoint, std::uint32_t instance) const {
  const HprPartner& partner = link_.partner();
  Route out;
  out.labels = endpoint;
  out.target = {partner.control_point, endpoint, instance};
  out.maximum = partner.maximum;
  out.return_maximum = partner.return_maximum;
  out.capacity = kCapacity;
  out.return_path = path_with(partner.label);
  out.return_links = link_to(partner.group, link_.options().identity.control_point);
  return out;
}

/// Make a transport connection that this node starts.
/// @param endpoint  The label of the part of this node.
HprCarrier::Path& HprCarrier::start_path(const Bytes& topic, std::uint8_t endpoint, const Route& route) {
  const LdlcLink::Options& link = link_.options();
  rtp::Connection::Options options;
  options.id = ++last_number_;
  options.source = {link.identity.control_point, {endpoint}, link.instance};
  options.maximum = route.maximum - NetworkPacket{{}, {}, {}, route.labels, {}}.encode().size();
  options.capacity = route.capacity;

  // The path to this node. The packets can arrive in a different order, and
  // an end node needs a search to find a new path.
  Bytes whole{0x00, 0x00, 0x00, 0x00, 0x00, kSwitching, 0xa8, 0x00};
  append32(whole, static_cast<std::uint32_t>(route.return_maximum));
  append32(whole, static_cast<std::uint32_t>(LdlcLink::kPathSwitchTime.count()));
  append32(whole, kAliveTime);
  append_vector(whole, VectorForm::LengthFirst, kPathLabels, route.return_path);
  constexpr std::size_t kVector = 4;
  whole[kVector] = static_cast<std::uint8_t>(whole.size() - kVector);
  rtp::align(whole);
  Bytes links{0x00, static_cast<std::uint8_t>(route.link_count)};
  append(links, route.return_links);
  append_vector(whole, VectorForm::LengthFirst, kReturnLinks, links);

  paths_.push_back({rtp::Connection(std::move(options), rtp::make_setup(topic, route.target),
                                    rtp::Segment::make(rtp::SegmentType::Switching, ByteView(whole).subspan(2))),
                    topic, route.labels, {}, 0, {}});
  return paths_.back();
}

/// Return a connection that a new session can use, or nullptr.
/// @param unit  The name of the unit, or empty for each one.
HprCarrier::Path* HprCarrier::find_path(const Bytes& topic, const std::string& unit) {
  const auto found = std::ranges::find_if(paths_, [&](const Path& path) {
    return path.topic == topic && !path.connection.ended() && (unit.empty() || path.units.contains(unit));
  });
  return found == paths_.end() ? nullptr : &*found;
}

/// Return the connection for the routes.
HprCarrier::Path& HprCarrier::route_path() {
  const Bytes topic = fixed_topic(kRouteTopic);
  Path* path = find_path(topic, "");
  return path != nullptr ? *path
                         : start_path(topic, LdlcLink::kRouteEndpoint,
                                      own_route(link_.partner().route_endpoint, link_.partner().route_instance));
}

/// Use the first packet of a connection that the other node starts.
/// @return nullptr if the packet is not correct.
HprCarrier::Path* HprCarrier::accept_path(const NetworkPacket& packet, const rtp::Packet& content) {
  const rtp::Segment* setup = content.find(rtp::SegmentType::Setup);
  const rtp::Segment* switching = content.find(rtp::SegmentType::Switching);
  if (setup == nullptr || switching == nullptr || !content.source) {
    return nullptr;
  }
  constexpr std::size_t kVectors = 4, kPathAt = 14, kMaximumAt = 2;
  const auto information = rtp::find_aligned(switching->data, kVectors, kSwitching);
  if (!information || information->size() < kPathAt) {
    return nullptr;
  }
  const auto labels = find_vector(information->subspan(kPathAt), VectorForm::LengthFirst, kPathLabels);
  const LdlcLink::Options& link = link_.options();
  Bytes path = labels ? labels_after_first(*labels) : Bytes{};
  append(path, content.source->identifier);
  rtp::Connection::Options options;
  options.id = ++last_number_;
  options.source = {link.identity.control_point, packet.labels, link.instance};
  constexpr std::size_t kSmallest = 768;
  options.maximum = std::clamp<std::size_t>(read32(*information, kMaximumAt), kSmallest, link_.partner().maximum) -
                    NetworkPacket{{}, {}, {}, path, {}}.encode().size();
  options.capacity = kCapacity;
  paths_.push_back({rtp::Connection(std::move(options), content), rtp::topic_of(*setup), std::move(path), {},
                    content.connection, content.source->control_point});
  return &paths_.back();
}

/// Use a packet of the network layer.
void HprCarrier::receive(const NetworkPacket& packet, std::vector<Unit>& units) {
  const auto content = rtp::Packet::decode(packet.data);
  if (!content) {
    return;
  }
  const bool selected = (content->connection & kSenderSelected) != 0;
  const auto found = std::ranges::find_if(paths_, [&](const Path& path) {
    return selected ? path.partner == content->connection && content->source &&
                          path.partner_node == content->source->control_point
                    : path.connection.id() == content->connection;
  });
  Path* path = found != paths_.end() ? &*found : selected ? accept_path(packet, *content) : nullptr;
  if (path == nullptr) {
    return;
  }
  for (const Bytes& message : path->connection.receive(*content, packet.slowdown, now())) {
    on_message(*path, message, units);
  }
  if (const auto signal = path->connection.take_signal()) {
    on_signal(*path, *signal);
  }
}

/// Use a signal of the other node.
void HprCarrier::on_signal(Path& path, rtp::Signal signal) {
  if (signal == rtp::Signal::AsksEnd) {
    const bool used = std::ranges::any_of(sessions_, [&](const auto& item) { return item.second.path == &path; });
    path.connection.send(used ? rtp::Signal::Refuses : rtp::Signal::Accepts, !used);
  }
}

/// Use a message of a transport connection.
void HprCarrier::on_message(Path& path, ByteView message, std::vector<Unit>& units) {
  if (path.topic == fixed_topic(kRouteTopic)) {
    on_route(path, message, units);
    return;
  }
  Unit unit;
  if (message.size() < kSessionHeader || (message[0] & 0xf0) != kFormat || !unit.decode(message.subspan(kSessionHeader))) {
    return;
  }
  unit.expedited = (message[0] & kExpedited) != 0;
  unit.sequence = static_cast<std::uint16_t>(read16(message, 2));
  const std::uint64_t address = std::uint64_t{read32(message, 4)} << 32 | read32(message, 8);
  const bool from_partner = (address & kSenderSelected) != 0;
  const std::uint64_t number = address & ~kSenderSelected;
  auto found = std::ranges::find_if(sessions_, [&](const auto& item) {
    return item.second.path == &path && (from_partner ? item.second.partner : item.second.own) == number;
  });
  const int request = request_of(unit);
  if (found == sessions_.end()) {
    if (!from_partner || request != code::kBind || unit.response) {
      return;
    }
    constexpr int kNumbers = 254;
    const int next = partner_addresses_++ % (kNumbers * kNumbers);
    const SessionAddress local{static_cast<std::uint8_t>(next % kNumbers + 1),
                               static_cast<std::uint8_t>(next / kNumbers + 1), false};
    Session session;
    session.own = ++last_number_;
    session.partner = number;
    session.path = &path;
    session.bind = unit.data;
    found = sessions_.insert_or_assign(local, std::move(session)).first;
    if (const auto bind = PeerBind::decode(unit.data)) {
      path.units.insert(bind->primary);
    }
  } else if (request == code::kBind && unit.response && !unit.exception) {
    found->second.partner = session_address_of(unit.data).value_or(0) & ~kSenderSelected;
  }
  unit.address = found->first;
  if (request == code::kUnbind && unit.response) {
    sessions_.erase(found);
  }
  units.push_back(std::move(unit));
}

// ---------------------------------------------------------------------------
// The sessions

void HprCarrier::send(const Unit& unit) {
  const int request = request_of(unit);
  if (request == code::kBind && !unit.response) {
    Session& session = sessions_[unit.address] = {};
    session.own = ++last_number_;
    session.waiting.push_back(unit);
    start_session(session, unit);
  } else if (const auto found = sessions_.find(unit.address); found != sessions_.end()) {
    if (found->second.path == nullptr) {
      found->second.waiting.push_back(unit);
    } else {
      transmit(found->second, unit);
      if (request == code::kUnbind && unit.response) {
        sessions_.erase(found);
      }
    }
  }
  flush();
}

void HprCarrier::release(SessionAddress address) { sessions_.erase(address); }

/// Select the connection for a session of this side.
void HprCarrier::start_session(Session& session, const Unit& unit) {
  const auto bind = PeerBind::decode(unit.data);
  if (!bind) {
    return;
  }
  session.bind = unit.data;
  session.unit = bind->secondary;
  session.topic = topic_for(*bind);
  const bool control = session.topic == fixed_topic(kControlMode);
  session.path = find_path(session.topic, control ? "" : session.unit);
  if (session.path == nullptr && control) {
    const HprPartner& partner = link_.partner();
    session.path = &start_path(session.topic, LdlcLink::kControlEndpoint,
                               own_route(partner.control_endpoint, partner.control_instance));
  }
  if (session.path == nullptr) {
    ask_route(session);
    return;
  }
  for (const Unit& waiting : std::exchange(session.waiting, {})) {
    transmit(session, waiting);
  }
}

/// Send a message on the connection of its session.
void HprCarrier::transmit(Session& session, const Unit& unit) {
  const std::uint64_t address = session.partner != 0 ? session.partner : session.own | kSenderSelected;
  if (unit.response && !unit.exception && request_of(unit) == code::kBind) {
    // The response tells the address for the messages to this node.
    Unit copy = unit;
    copy.data = add_session_address(session.bind, unit.data, session.own | kSenderSelected);
    session.path->connection.send(encode_message(copy, address));
  } else {
    session.path->connection.send(encode_message(unit, address));
  }
}

// ---------------------------------------------------------------------------
// The routes

/// Return the vector data that describes this link.
/// @param reverse  True for the direction from the last node to the first one.
Bytes HprCarrier::route_information(bool reverse) const {
  const std::size_t maximum = link_.partner().maximum;
  Bytes out{static_cast<std::uint8_t>((reverse ? kReverse : 0) | kChangesOrder), 0x00};
  append32(out, static_cast<std::uint32_t>(maximum));
  append32(out, 1200 * 1000 / kCapacity);  // The time for 1200 bits in microseconds.
  append32(out, kCapacity);
  append32(out, 0);  // The link has no cost.
  append_vector(out, VectorForm::LengthFirst, kPathLabels, path_with(Bytes{LdlcLink::kLinkLabel}));
  return out;
}

/// Ask the next node for the route to a unit.
void HprCarrier::ask_route(Session& session) {
  const std::string& name = link_.options().identity.control_point;
  session.asks_route = ProcedureId::make(name);
  // A request with one link, and the last node is at its end.
  Bytes data{0x00, 0x01};
  data.resize(kRouteVectors - 4);
  append_vector(data, VectorForm::LengthFirst, vector::kNetworkName, typed_name(kUnitName, session.unit));
  append_vector(data, VectorForm::LengthFirst, vector::kRoute, make_route(group(), link_.partner().control_point));
  append_vector(data, VectorForm::LengthFirst, vector::kProcedure, session.asks_route->encode());
  // The topic has the class of service after its first byte.
  append(data, ByteView(session.topic).subspan(1));
  append_vector(data, VectorForm::LengthFirst, kInformation, route_information(false));
  route_path().connection.send(make_record(kRouteRecord, data));
}

/// Use a question for a route, or its answer.
void HprCarrier::on_route(Path& path, ByteView record, std::vector<Unit>& units) {
  if (record.size() < kRouteVectors || read16(record, 2) != kRouteRecord) {
    return;
  }
  const ByteView vectors = record.subspan(kRouteVectors);
  if ((record[4] & kReply) == 0) {
    answer_route(path, vectors);
    return;
  }
  const auto find = [&](std::uint8_t key) { return find_vector(vectors, VectorForm::LengthFirst, key); };
  const auto number = find(vector::kProcedure);
  const auto procedure = number ? ProcedureId::decode(*number) : std::nullopt;
  const auto found = std::ranges::find_if(sessions_, [&](const auto& item) {
    return item.second.asks_route && procedure && *item.second.asks_route == *procedure;
  });
  if (found == sessions_.end()) {
    return;
  }
  Session& session = found->second;
  session.asks_route.reset();
  const auto label = find(kLabel), instance = find(kInstance), name = find(vector::kNetworkName),
             links = find(vector::kRoute), forward = find_information(vectors, false),
             reverse = find_information(vectors, true);
  if (!label || !name || name->empty() || !links || links->size() < 2 || !forward || !reverse) {
    // Give the session a negative answer with the cause.
    const auto cause = find(vector::kSenseData);
    Unit answer = session.waiting.front().make_response(cause && cause->size() >= 4 ? read32(*cause, 0)
                                                                                   : std::uint32_t{kUnavailableResource});
    sessions_.erase(found);
    units.push_back(std::move(answer));
    return;
  }
  const auto labels_in = [](ByteView information) {
    return find_vector(information.subspan(kInformationVectors), VectorForm::LengthFirst, kPathLabels).value_or(ByteView{});
  };
  constexpr std::size_t kMaximumAt = 2, kCapacityAt = 10, kSmallest = 768;
  Route route;
  route.labels = labels_after_first(labels_in(*forward));
  append(route.labels, *label);
  route.target = {from_ebcdic(name->subspan(1)), Bytes(label->begin(), label->end()),
                  instance && instance->size() >= 4 ? read32(*instance, 0) : 0};
  route.maximum = std::clamp<std::size_t>(read32(*forward, kMaximumAt), kSmallest, link_.partner().maximum);
  route.return_maximum = read32(*reverse, kMaximumAt);
  route.capacity = read32(*forward, kCapacityAt);
  const ByteView back = labels_in(*reverse), descriptors = links->subspan(2);
  route.return_path.assign(back.begin(), back.end());
  route.return_links.assign(descriptors.begin(), descriptors.end());
  route.link_count = (*links)[0];

  // A second unit in the same part of the same node uses the same connection.
  const auto same = std::ranges::find_if(paths_, [&](const Path& item) {
    return item.topic == session.topic && item.labels == route.labels && !item.connection.ended();
  });
  session.path = same != paths_.end() ? &*same : &start_path(session.topic, LdlcLink::kUnitEndpoint, route);
  session.path->units.insert(session.unit);
  for (const Unit& waiting : std::exchange(session.waiting, {})) {
    transmit(session, waiting);
  }
}

/// Answer a question for the route to a unit of this node.
/// @param vectors  The vectors of the question.
void HprCarrier::answer_route(Path& path, ByteView vectors) {
  // The answer is positive for each unit. The owner of the sessions refuses
  // the BIND for a unit that does not exist.
  const LdlcLink::Options& link = link_.options();
  const HprPartner& partner = link_.partner();
  Bytes data{kReply, 0x01, 0xa0, 0x00};
  append32(data, static_cast<std::uint32_t>(LdlcLink::kPathSwitchTime.count()));
  data.resize(kRouteVectors - 4);
  const auto add = [&](std::uint8_t key, ByteView content) {
    append_vector(data, VectorForm::LengthFirst, key, content);
  };
  const auto copy = [&](std::uint8_t key) {
    if (const auto found = find_vector(vectors, VectorForm::LengthFirst, key)) {
      add(key, *found);
    }
  };
  copy(kInformation);
  add(vector::kNetworkName, typed_name(kNodeName, link.identity.control_point));
  copy(vector::kProcedure);
  Bytes route{0x01, 0x00};
  append(route, link_to(partner.group, partner.control_point));
  add(vector::kRoute, route);
  copy(vector::kClassOfService);
  add(kLabel, Bytes{LdlcLink::kUnitEndpoint});
  Bytes instance;
  append32(instance, link.instance);
  add(kInstance, instance);
  add(kInformation, route_information(true));
  path.connection.send(make_record(kRouteRecord, data));
}

}  // namespace openpcomm::sna
