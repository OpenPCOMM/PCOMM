// SPDX-License-Identifier: AGPL-3.0-only
// The link of Enterprise Extender: a connection between two nodes on an IP
// network, with UDP. It finds a failure of the network, but it does not
// repeat lost data.
// Refer to RFC 2353, "APPN/HPR in IP Networks".
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

#include "openpcomm/datagram_port.h"
#include "openpcomm/sna_link.h"

namespace openpcomm::sna {

/// What the other node told about itself for High-Performance Routing.
struct HprPartner {
  std::string control_point;    ///< The complete name of its control point.
  int group = 0;                ///< The number of the connection.
  std::size_t maximum = 0;      ///< The longest packet to the other node.
  std::size_t return_maximum = 0;  ///< The longest packet from it.
  Bytes label;                  ///< The label of this link in the direction to this node.
  Bytes control_endpoint;       ///< The part of the node for the sessions of the control points.
  std::uint32_t control_instance = 0;
  Bytes route_endpoint;         ///< The part of the node that finds a route.
  std::uint32_t route_instance = 0;
};

/// The priorities of the packets. Each one has its own UDP port.
enum class Priority : std::uint8_t { Low = 0, Medium = 1, High = 2, Network = 3 };

/// The link between two nodes (logical data link control, LDLC).
class LdlcLink : public LinkStatus {
 public:
  using Clock = std::chrono::steady_clock;
  using Milliseconds = std::chrono::milliseconds;

  /// The ports of Enterprise Extender. The first one is for the link, and
  /// the others are for the priorities, from the highest to the lowest one.
  static constexpr int kFirstPort = 12000;
  static std::vector<int> ports();

  // The labels of this node. The first bit is always set.
  static constexpr std::uint8_t kLinkLabel = 0x80, kControlEndpoint = 0x81, kRouteEndpoint = 0x82,
                                kUnitEndpoint = 0x83;
  /// The time that the two sides can use to find a different path.
  static constexpr Milliseconds kPathSwitchTime{120000};

  struct Options {
    NodeIdentity identity;             ///< It must have the name of the node.
    std::uint8_t service = 0x04;       ///< The address of the service (SAP) of the two nodes.
    std::uint8_t packet_service = 0xc8;  ///< The address for the packets of this node.
    std::size_t maximum = 1461;        ///< The longest packet, for an IP network with 1492 bytes.
    std::uint32_t instance = 0;        ///< A number that is new after each start.
    int attempts = 3;
    Milliseconds reply_time{10000};    ///< The time to wait for an answer.
    Milliseconds idle_time{10000};     ///< The time between two tests of the link.
    std::function<Clock::time_point()> now = Clock::now;
  };

  /// @param port     The UDP port.
  /// @param options  The settings.
  LdlcLink(std::unique_ptr<DatagramPort> port, Options options);

  void open();
  /// End the connection, and tell it to the other node.
  void close();
  /// Do the work that is possible now.
  /// @return The packets of the network layer that arrived.
  std::vector<Bytes> poll();
  /// Send a packet of the network layer.
  void send(Priority priority, ByteView packet);
  /// Return the description of the other node. It is correct if the link is open.
  const HprPartner& partner() const { return partner_; }
  const Options& options() const { return options_; }
  void set_window(void* window, unsigned message) override { port_->set_window(window, message); }

 private:
  void fail(const std::string& error);
  void receive(ByteView frame, std::vector<Bytes>& packets);
  void on_exchange(bool response, ByteView data);
  bool learn_partner(ByteView data);
  void send_frame(std::uint8_t control, bool response, ByteView data = {});
  void send_exchange(bool response, ByteView received = {});
  void on_time(Clock::time_point now);
  void start_timer(Milliseconds time) { deadline_ = options_.now() + time; }

  std::unique_ptr<DatagramPort> port_;
  Options options_;
  HprPartner partner_;
  std::uint8_t partner_service_ = 0xc8;  ///< The address for the packets to the other node.
  Bytes received_;                       ///< The last identification of the other node.
  bool sent_end_ = false;                ///< The last message told that the exchange is complete.
  bool tests_ = false;                   ///< A test of the link has no answer.
  int tries_ = 0;
  Clock::time_point deadline_{};
  Clock::time_point opened_{};
};

}  // namespace openpcomm::sna
