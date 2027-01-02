// SPDX-License-Identifier: AGPL-3.0-only
// Tests for Enterprise Extender. The bytes have the form of RFC 2353 and of
// the chapters 1, 2, 4, 9 and 13 of the public manual GA27-3136-20.
#include "openpcomm/sna_hpr.h"

#include <algorithm>
#include <deque>

#include "openpcomm/sna_dlur.h"
#include "openpcomm/session3270.h"
#include "peer_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using namespace std::chrono_literals;
using test::bytes;
using test::words;

namespace {

/// A port without a network.
class MemoryDatagrams : public DatagramPort {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  std::vector<Datagram> poll() override { return std::exchange(input, {}); }
  void send(int port, ByteView data) override { output.push_back({port, Bytes(data.begin(), data.end())}); }

  std::vector<Datagram> input;
  std::deque<Datagram> output;
};

// The identifications of the host: the start, a proposal, and the end with
// its role (primary) and the number of the connection (X'15').
const std::string kHostVectors =
    "0E 09 F4 D5 C5 E3 4B C8 D6 E2 E3 61 1F F8 00 02 90 01 03 80 C9 17 81 05 00 00 01 D4 C0 00 "
    "A1 A2 A3 A4 B1 B2 B3 B4 02 D0 01 02 D0 02";
const std::string kHostStart = "32 28 FF F0 00 01 00 00 B0 F8 00 00 00 00 00 00 15 01 0B 71 00 05 B5 00 00 00 00 07 00 "
                               "0E 09 F4 D5 C5 E3 4B C8 D6 E2 E3";
const std::string kHostEnd =
    "32 49 FF F0 00 01 00 00 B0 F4 00 00 80 00 00 00 15 01 0B 51 00 05 B5 00 00 00 00 07 00 " + kHostVectors;

/// A carrier and the host on its network.
struct HprTest {
  HprTest() {
    auto memory = std::make_unique<MemoryDatagrams>();
    port = memory.get();
    LdlcLink::Options options;
    options.identity.control_point = "NET.PC";
    options.identity.number = 0x12345;
    options.identity.end_node = true;
    options.instance = 0x01020304;
    options.now = [this] { return now; };
    carrier = std::make_unique<HprCarrier>(std::move(memory), options);
    carrier->open();
    run();
  }
  /// Let the carrier work.
  void run() {
    for (Unit& unit : carrier->poll()) {
      units.push_back(std::move(unit));
    }
  }
  /// Send a datagram of the host.
  void receive(int number, const Bytes& data) {
    port->input.push_back({number, data});
    run();
  }
  void receive(const std::string& text) { receive(12000, bytes(text)); }
  /// Return the next datagram for the control of the link.
  std::string next() {
    while (!port->output.empty()) {
      const DatagramPort::Datagram out = std::move(port->output.front());
      port->output.pop_front();
      if (out.port == 12000) {
        return words(out.data);
      }
    }
    return "";
  }
  /// Do the exchange. The name of this node is higher, thus it starts the
  /// connection for the routes, which gets the index zero.
  void connect() {
    receive("04 05 BF " + kHostStart);
    receive("04 05 BF " + kHostEnd);
    receive("C8 C9 03 A6 10 00 01 FF 00 03");
    CHECK(carrier->state() == LinkState::Open);
    while (port->output.front().port == 12000) {
      port->output.pop_front();
    }
    CHECK(messages().empty());
    CHECK_EQ(connections.size(), std::size_t{1});
    CHECK_EQ(words(rtp::topic_of(*connections[0].setup.find(rtp::SegmentType::Setup))),
             words(bytes("00 D9 E2 C5 E3 E4 D7")));
  }

  /// Use the packets of the node. The host accepts each connection.
  /// @return The messages.
  std::vector<Bytes> messages() {
    std::vector<Bytes> out;
    for (auto& datagram : std::exchange(port->output, {})) {
      const auto network = NetworkPacket::decode(ByteView(datagram.data).subspan(3));
      const auto packet = rtp::Packet::decode(network->data);
      last = *network;
      const bool starts = packet->find(rtp::SegmentType::Setup) != nullptr;
      if (starts) {
        rtp::Connection::Options options;
        options.id = 0x100 + connections.size();
        options.source = {"NET.HOST", network->labels, 1};
        connections.push_back({rtp::Connection(options, *packet), packet->source->identifier, *packet});
      }
      Host& host = starts ? connections.back() : *std::ranges::find(connections, packet->connection, [](const Host& item) { return item.connection.id(); });
      for (Bytes& message : host.connection.receive(*packet, rtp::Rate::Action::Normal, now)) {
        out.push_back(std::move(message));
      }
    }
    flush();
    return out;
  }
  /// Send the packets of the host.
  void flush() {
    now += 1ms;
    for (Host& host : connections) {
      for (const auto& packet : host.connection.poll(now)) {
        Bytes frame{0xc8, 0xc9, 0x03};
        append(frame, NetworkPacket{Priority::Network, packet.urgent, {}, host.labels, packet.data}.encode());
        receive(12001, frame);
      }
    }
  }
  /// Send a message of the host on a connection.
  void tell(std::size_t connection, const Bytes& message) {
    connections[connection].connection.send(message);
    flush();
  }

  /// Let the host ask for the end of a connection, and get the answer.
  void ask_end(std::size_t connection) {
    connections[connection].connection.send(rtp::Signal::AsksEnd);
    flush();
    while (!port->output.empty()) {
      messages();
    }
  }

  struct Host {
    rtp::Connection connection;
    Bytes labels;
    rtp::Packet setup;
  };
  rtp::Clock::time_point now = rtp::Clock::time_point{} + 1h;
  MemoryDatagrams* port = nullptr;
  std::unique_ptr<HprCarrier> carrier;
  std::deque<Unit> units;
  std::vector<Host> connections;
  NetworkPacket last;
};

/// Return a BIND for the tests.
PeerBind make_bind(const std::string& class_of_service) {
  PeerBind bind;
  bind.primary = "NET.PC";
  bind.secondary = "NET.HOST";
  bind.mode = bind.class_of_service = class_of_service;
  bind.network_priority = class_of_service.starts_with("CPSV");
  bind.procedure = {{1, 2, 3, 4, 5, 6, 7, 8}, "NET.PC"};
  return bind;
}

Unit bind_request(const SessionAddress& address, const PeerBind& bind) {
  Unit unit = make_request(address, Category::Session, bind.encode());
  unit.sequence = 1;
  return unit;
}

}  // namespace

TEST(hpr_header_of_the_network_layer) {
  const NetworkPacket packet{Priority::High, true, {}, {0x90, 0x01, 0xd0, 0x01}, {0x55}};
  CHECK_EQ(words(packet.encode()), words(bytes("C4 08 90 01 D0 01 FF 00 55")));
  const auto read = NetworkPacket::decode(bytes("C2 06 D0 01 FF 00 77 88"));
  CHECK(read && read->priority == Priority::Medium && !read->urgent);
  CHECK(read->slowdown == rtp::Rate::Action::Slowdown2);
  CHECK_EQ(words(read->labels), "d0 01");
  CHECK_EQ(words(read->data), "77 88");
  CHECK(!NetworkPacket::decode(bytes("C6 00 D0 01")));
  CHECK(!NetworkPacket::decode(bytes("2D 00 01 01 00 01 6B 80 00 31")));
}

TEST(ldlc_exchange_starts_the_link) {
  HprTest test;
  // The start, with the vector for the number of the connection.
  const std::string own = " 05 D1 23 45 00 00 B0 ";
  const std::string rest = " 01 0B 41 00 05 B5 00 00 00 00 07 00 ";
  const std::string names = "10 0F 00 0E 11 0C 0B 06 D6 D7 C5 D5 D7 C3 D6 D4 D4 0E 07 F4 D5 C5 E3 4B D7 C3 ";
  CHECK_EQ(test.next(), words(bytes("04 04 BF 32 3E" + own + "BA 00 00 00 00 00 00 00" + rest + names +
                                    "46 05 05 80 00 00 00")));
  // The host tells its number, but not yet its role. This node tells that
  // it can use the new end of the exchange, and that it is not complete.
  test.receive("04 05 BF " + kHostStart);
  const std::string hpr = "61 1C F8 00 01 80 03 80 C8 15 81 05 B5 00 01 D4 C0 00 01 02 03 04 01 02 03 04 01 81 01 82";
  CHECK_EQ(test.next(), words(bytes("04 04 BF 32 55" + own + "B6 00 00 80 00 00 00 15" + rest + names + hpr)));
  // The last message is complete.
  test.receive("04 05 BF " + kHostEnd);
  CHECK_EQ(test.next(), words(bytes("04 04 BF 32 55" + own + "B6 00 00 C0 00 00 00 15" + rest + names + hpr)));
  CHECK(test.carrier->state() == LinkState::Connecting);
  // An answer with the same data needs no new message.
  test.receive("04 05 BF " + kHostEnd);
  CHECK_EQ(test.next(), "");
  // The service for the packets comes from the exchange (X'C9').
  test.receive("C8 C9 03 A6 10 00 01 FF 00 03");
  CHECK_EQ(test.next(), words(bytes("C9 C8 03 A6 10 00 01 FF 00 04")));
  CHECK(test.carrier->state() == LinkState::Open);
  CHECK_EQ(test.carrier->group(), 0x15);
  // The host did not get the confirmation.
  test.receive("C8 C9 03 A6 10 00 01 FF 00 03");
  CHECK_EQ(test.next(), words(bytes("C9 C8 03 A6 10 00 01 FF 00 04")));
}

TEST(ldlc_tests_the_link) {
  HprTest test;
  test.connect();
  test.receive("04 04 F3 01 02");
  CHECK_EQ(test.next(), words(bytes("04 05 F3 01 02")));
  test.now += 10s;
  test.run();
  CHECK_EQ(test.next(), words(bytes("04 04 F3")));
  test.receive("04 05 F3");
  for (int i = 0; i < 3; ++i) {
    test.now += 10s;
    test.run();
    CHECK_EQ(test.next(), words(bytes("04 04 F3")));
  }
  test.now += 10s;
  test.run();
  CHECK_EQ(test.carrier->error(), "The host does not answer.");
}

TEST(ldlc_tells_why_it_ends) {
  HprTest refused;
  refused.receive("04 05 BF " + kHostStart + " 22 07 00 1E 00 10 16 00 31");
  CHECK_EQ(refused.carrier->error(), "The host refused the identification of this node (sense 10160031).");
  HprTest other;
  other.receive("04 05 BF 32 1D FF F0 00 01 00 00 B0 F4 00 00 80 00 00 00 15 01 0B 51 00 05 B5 00 00 00 00 07 00");
  CHECK_EQ(other.carrier->error(), "The host does not use High-Performance Routing for this connection.");
  HprTest ends;
  ends.connect();
  ends.receive("04 04 53");
  CHECK_EQ(ends.next(), words(bytes("04 05 1F")));
  CHECK_EQ(ends.carrier->error(), "The host ended the connection.");
}

TEST(hpr_session_of_the_control_points) {
  HprTest test;
  test.connect();
  const PeerBind bind = make_bind(kControlMode);
  const SessionAddress address = test.carrier->new_address();
  test.carrier->send(bind_request(address, bind));
  CHECK_EQ(test.port->output.front().port, 12001);
  auto messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK(test.last.priority == Priority::Network);
  CHECK_EQ(words(test.last.labels), "d0 01");
  const rtp::Packet& setup = test.connections[1].setup;
  CHECK_EQ(words(rtp::topic_of(*setup.find(rtp::SegmentType::Setup))), words(bytes("00 C3 D7 E2 E5 C3 D4 C7")));
  // The path to this node: the longest packet, the times, the label of the
  // host for the link, and the link.
  CHECK_EQ(words(setup.find(rtp::SegmentType::Switching)->data),
           words(bytes("0C 14 00 00 16 83 A8 00 00 00 05 00 00 01 D4 C0 00 00 07 08 06 67 04 00 90 01 00 00 "
                       "11 85 00 01 0D 46 0B 80 15 06 D5 C5 E3 4B D7 C3 21 00 00 00")));
  // The header with the address that this side selected, and the BIND.
  CHECK_EQ(words(Bytes(messages[0].begin(), messages[0].begin() + 16)),
           words(bytes("5D 00 00 01 81 02 03 04 00 00 00 02 6B 80 00 31")));
  // The response tells the address of the host.
  Unit response = bind_request(address, bind).make_response();
  response.data = add_session_address(bind.encode(), bind.encode_response(bind.encode()), 0x8000000000000077);
  Bytes answer = bytes("5D 00 00 01 01 02 03 04 00 00 00 02");
  append(answer, response.encode());
  test.tell(1, answer);
  CHECK_EQ(test.units.size(), std::size_t{1});
  CHECK(test.units[0].address == address && test.units[0].response);
  Unit data = make_request(address, Category::Data, bytes("C1 C2"));
  data.sequence = 1;
  test.carrier->send(data);
  messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK_EQ(words(messages[0]), words(bytes("5C 00 00 01 00 00 00 00 00 00 00 77 03 80 00 C1 C2")));
}

TEST(hpr_asks_for_the_route_to_a_unit) {
  HprTest test;
  test.connect();
  const SessionAddress address = test.carrier->new_address();
  test.carrier->send(bind_request(address, make_bind("#INTER")));
  auto messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK_EQ(words(test.last.labels), "d0 02");
  // The name of the unit, the links, the procedure, the class of service,
  // and the information of this node.
  const Bytes record = messages[0];
  const auto procedure = find_vector(ByteView(record).subspan(16), VectorForm::LengthFirst, 0x60);
  CHECK_EQ(words(record),
           words(bytes("00 62 12 CE 00 01 00 00 00 00 00 00 00 00 00 00 "
                       "0B 0E F3 D5 C5 E3 4B C8 D6 E2 E3 "
                       "13 2B 01 01 0F 46 0D 80 15 08 D5 C5 E3 4B C8 D6 E2 E3 00 11 60 " +
                       words(Bytes(procedure->begin(), procedure->end())) +
                       " 0A 2C 01 06 7B C9 D5 E3 C5 D9 "
                       "19 80 40 00 00 00 05 B5 00 00 00 78 00 00 27 10 00 00 00 00 05 67 03 00 80")));
  // The host gives a route with one more node.
  Bytes answer = bytes("00 00 12 CE 80 01 20 00 00 01 D4 C0 00 00 00 00 "
                       "1E 80 40 00 00 00 04 00 00 00 01 00 00 00 07 D0 00 00 00 00 0A 67 03 00 80 05 00 A1 A2 A3 "
                       "0B 0E F4 D5 C5 E3 4B C5 D5 C4 F1 11 60 " +
                       words(Bytes(procedure->begin(), procedure->end())) +
                       " 11 2B 01 00 0D 46 0B 80 15 06 D5 C5 E3 4B D7 C3 21 "
                       "03 26 D5 06 39 00 00 00 09 "
                       "1A 80 C0 00 00 00 04 00 00 00 01 00 00 00 07 D0 00 00 00 00 06 67 04 00 90 01");
  answer[1] = static_cast<std::uint8_t>(answer.size());
  test.tell(0, answer);
  messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK(test.last.priority == Priority::Medium);
  CHECK_EQ(words(test.last.labels), "a1 a2 a3 d5");
  const rtp::Packet& setup = test.connections[1].setup;
  CHECK_EQ(words(rtp::topic_of(*setup.find(rtp::SegmentType::Setup))),
           words(bytes("80 0A 2C 01 06 7B C9 D5 E3 C5 D9")));
  CHECK_EQ(words(Bytes(messages[0].begin() + 12, messages[0].begin() + 16)), "6b 80 00 31");
  // A second session to the same unit uses the same connection.
  test.carrier->send(bind_request(test.carrier->new_address(), make_bind("#INTER")));
  CHECK_EQ(test.messages().size(), std::size_t{1});
  CHECK_EQ(test.connections.size(), std::size_t{2});
}

TEST(hpr_tells_that_a_route_does_not_exist) {
  HprTest test;
  test.connect();
  const SessionAddress address = test.carrier->new_address();
  test.carrier->send(bind_request(address, make_bind("#INTER")));
  const Bytes record = test.messages()[0];
  const auto procedure = find_vector(ByteView(record).subspan(16), VectorForm::LengthFirst, 0x60);
  Bytes answer = bytes("00 00 12 CE 80 01 00 00 00 00 00 00 00 00 00 00 07 35 08 55 00 02 00 11 60 " +
                       words(Bytes(procedure->begin(), procedure->end())));
  answer[1] = static_cast<std::uint8_t>(answer.size());
  test.tell(0, answer);
  CHECK_EQ(test.units.size(), std::size_t{1});
  CHECK(test.units[0].address == address && test.units[0].exception);
  CHECK_EQ(*test.units[0].sense, 0x08550002U);
}

TEST(hpr_accepts_the_sessions_of_the_host) {
  HprTest test;
  test.connect();
  // The host asks for the route to a unit of this node.
  const auto start = [&](std::uint64_t id, const Bytes& topic, std::uint8_t target) {
    rtp::Connection::Options options;
    options.id = id;
    options.source = {"NET.HOST", bytes("D0 05"), 1};
    test.connections.push_back(
        {rtp::Connection(options, rtp::make_setup(topic, {"NET.PC", {target}, 0x01020304}),
                         rtp::Segment::make(rtp::SegmentType::Switching,
                                            bytes("00 00 15 83 80 00 00 00 05 B5 00 01 D4 C0 00 00 07 08 05 67 03 00 80"))),
         {target}, {}});
  };
  start(0x55, bytes("00 D9 E2 C5 E3 E4 D7"), 0x82);
  test.tell(1, bytes("00 4F 12 CE 00 01 00 00 00 00 00 00 00 00 00 00 0A 0E F3 D5 C5 E3 4B D3 E4 F2 "
                     "13 60 09 08 07 06 05 04 03 02 08 D5 C5 E3 4B C8 D6 E2 E3 08 2C 02 04 7B C2 C1 E3 "
                     "1A 80 40 00 00 00 05 B5 00 00 00 01 00 00 27 10 00 00 00 00 06 67 04 00 90 01"));
  auto messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK_EQ(words(test.last.labels), "d0 05");
  CHECK_EQ(words(messages[0]),
           words(bytes("00 83 12 CE 80 01 A0 00 00 01 D4 C0 00 00 00 00 "
                       "1A 80 40 00 00 00 05 B5 00 00 00 01 00 00 27 10 00 00 00 00 06 67 04 00 90 01 "
                       "09 0E F4 D5 C5 E3 4B D7 C3 13 60 09 08 07 06 05 04 03 02 08 D5 C5 E3 4B C8 D6 E2 E3 "
                       "13 2B 01 00 0F 46 0D 80 15 08 D5 C5 E3 4B C8 D6 E2 E3 21 08 2C 02 04 7B C2 C1 E3 "
                       "03 26 83 06 39 01 02 03 04 "
                       "19 80 C0 00 00 00 05 B5 00 00 00 78 00 00 27 10 00 00 00 00 05 67 03 00 80")));
  // It then starts a session with a display.
  start(0x56, bytes("80 08 2C 02 04 7B C2 C1 E3"), 0x83);
  test.tell(2, bytes("5D 00 00 09 80 00 00 00 00 00 00 33 6B 80 00 31 01 03 03 B1 90 30 82 00 00 85 87 00 00 02 00 00 "
                     "00 00 00 18 50 18 50 7E 00 00 00 00 00 07 D5 C5 E3 4B D3 E4 F2 60 11 01 02 03 04 05 06 07 08 "
                     "08 D5 C5 E3 4B C8 D6 E2 E3"));
  CHECK_EQ(test.units.size(), std::size_t{1});
  CHECK(test.units[0].address == (SessionAddress{1, 1, false}));
  test.messages();
  // The short response of the display becomes a complete one.
  test.carrier->send(test.units[0].make_response());
  messages = test.messages();
  CHECK_EQ(messages.size(), std::size_t{1});
  CHECK(test.last.priority == Priority::High);
  const std::string response = words(messages[0]);
  CHECK_EQ(response.substr(0, 47), words(bytes("5D 00 00 09 00 00 00 00 00 00 00 33 EB 80 00 31")));
  CHECK_EQ(response.substr(response.size() - 29), words(bytes("62 08 81 02 03 04 00 00 00 04")));
  // The host ends the session, and then the connection.
  const SessionAddress address = test.units[0].address;
  test.units.clear();
  test.tell(2, bytes("5D 00 00 0A 01 02 03 04 00 00 00 04 6B 80 00 32 01"));
  CHECK_EQ(words(test.units.at(0).data), "32 01");
  test.ask_end(2);
  CHECK(test.connections[2].connection.take_signal() == rtp::Signal::Refuses);
  Unit end = test.units[0].make_response();
  CHECK(end.address == address);
  test.carrier->send(end);
  test.messages();
  test.ask_end(2);
  CHECK(test.connections[2].connection.take_signal() == rtp::Signal::Accepts);
}
