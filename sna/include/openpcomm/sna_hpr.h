// SPDX-License-Identifier: AGPL-3.0-only
// Enterprise Extender: the sessions between two nodes go in transport
// connections of High-Performance Routing (HPR), on an IP network.
// Refer to the public manual GA27-3136-20, "SNA Formats", chapters 2, 4, 9
// and 13, and to RFC 2353, "APPN/HPR in IP Networks".
#pragma once

#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "openpcomm/sna_bind.h"
#include "openpcomm/sna_carrier.h"
#include "openpcomm/sna_ldlc.h"
#include "openpcomm/sna_rtp.h"

namespace openpcomm::sna {

/// The header of the network layer (NHDR) and its data.
struct NetworkPacket {
  Priority priority = Priority::Network;
  bool urgent = false;
  rtp::Rate::Action slowdown = rtp::Rate::Action::Normal;  ///< A node of the path has too much data.
  Bytes labels;  ///< The path that remains. The last label is the part of the last node.
  Bytes data;

  Bytes encode() const;
  static std::optional<NetworkPacket> decode(ByteView bytes);
};

/// Carries the messages of sessions on transport connections.
class HprCarrier : public Carrier {
 public:
  /// @param port     The UDP port.
  /// @param options  The settings of the link.
  HprCarrier(std::unique_ptr<DatagramPort> port, LdlcLink::Options options);

  void open() override;
  void close() override;
  std::vector<Unit> poll() override;
  void send(const Unit& unit) override;
  SessionAddress new_address() override { return addresses_.next(); }
  std::size_t maximum() const override { return 4096; }
  int group() const override { return link_.partner().group; }
  void release(SessionAddress address) override;
  void set_window(void* window, unsigned message) override { link_.set_window(window, message); }

 private:
  /// A way through the network to a part of a node.
  struct Route {
    Bytes labels;        ///< The labels after this link, with the one of the part of the node.
    rtp::Endpoint target;
    std::size_t maximum = 0;         ///< The longest packet to the other node.
    std::size_t return_maximum = 0;  ///< The longest packet from it.
    std::uint32_t capacity = 0;      ///< The speed of the slowest link in Kbps.
    Bytes return_path;   ///< The vector data X'67' of the way to this node.
    Bytes return_links;  ///< The vectors X'46' of the way to this node.
    int link_count = 1;  ///< The number of these vectors.
  };
  /// A transport connection, and its use.
  struct Path {
    rtp::Connection connection;
    Bytes topic;
    Bytes labels;
    std::set<std::string> units;  ///< The units that the connection goes to.
    std::uint64_t partner = 0;    ///< The identifier that the other node selected at the start, or zero.
    std::string partner_node;
  };
  struct Session {
    std::uint64_t own = 0;      ///< The address that the other node must use.
    std::uint64_t partner = 0;  ///< The address that this node must use, or zero.
    Path* path = nullptr;
    Bytes bind;
    std::string unit;           ///< The name of the secondary unit.
    Bytes topic;
    std::optional<ProcedureId> asks_route;
    std::vector<Unit> waiting;  ///< The messages that wait for the route.
  };

  rtp::Clock::time_point now() const { return link_.options().now(); }
  void reset();
  void flush();
  Path& start_path(const Bytes& topic, std::uint8_t endpoint, const Route& route);
  Path* find_path(const Bytes& topic, const std::string& unit);
  Path& route_path();
  Path* accept_path(const NetworkPacket& packet, const rtp::Packet& content);
  Route own_route(const Bytes& endpoint, std::uint32_t instance) const;
  void receive(const NetworkPacket& packet, std::vector<Unit>& units);
  void on_signal(Path& path, rtp::Signal signal);
  void on_message(Path& path, ByteView message, std::vector<Unit>& units);
  void drop_path(Path& path, std::vector<Unit>& units);

  void start_session(Session& session, const Unit& bind);
  void transmit(Session& session, const Unit& unit);
  void ask_route(Session& session);
  void on_route(Path& path, ByteView record, std::vector<Unit>& units);
  void answer_route(Path& path, ByteView vectors);
  Bytes route_information(bool reverse) const;

  LdlcLink link_;
  AddressSource addresses_;
  AddressSource partner_addresses_{false};
  std::uint64_t last_number_ = 0;
  std::list<Path> paths_;
  std::map<SessionAddress, Session> sessions_;
};

}  // namespace openpcomm::sna
