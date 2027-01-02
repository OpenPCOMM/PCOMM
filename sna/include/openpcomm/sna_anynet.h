// SPDX-License-Identifier: AGPL-3.0-only
// AnyNet: each SNA session uses one TCP connection.
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "openpcomm/datagram_port.h"
#include "openpcomm/sna_carrier.h"
#include "openpcomm/sna_mptn.h"
#include "openpcomm/sna_pacing.h"
#include "openpcomm/stream_port.h"

namespace openpcomm::sna {

/// Carries the messages of sessions on TCP connections. The network has no
/// sessions between the control points, and TCP does the pacing.
class AnyNetCarrier : public Carrier {
 public:
  using Clock = std::chrono::steady_clock;
  /// The settings, which a test changes.
  struct Options {
    std::uint32_t instance = 0;  ///< A number for this start of the program. Zero makes one.
    std::chrono::milliseconds answer_time = std::chrono::seconds(3);  ///< For expedited data on a connection.
    std::chrono::milliseconds again_time = std::chrono::seconds(10);  ///< For a datagram.
    std::chrono::milliseconds quiet_time = std::chrono::seconds(60);  ///< The longest time without news.
    std::function<Clock::time_point()> now = Clock::now;
  };

  /// @param streams    The TCP port.
  /// @param datagrams  The UDP port.
  /// @param options    The settings.
  AnyNetCarrier(std::unique_ptr<StreamPort> streams, std::unique_ptr<DatagramPort> datagrams, Options options);

  void open() override;
  void close() override;
  std::vector<Unit> poll() override;
  void send(const Unit& unit) override;
  SessionAddress new_address() override { return addresses_.next(); }
  std::size_t maximum() const override { return 4096; }
  void release(SessionAddress address) override { sessions_.erase(address); }
  void set_window(void* window, unsigned message) override;

 private:
  /// An expedited message without an answer.
  struct Waiting {
    std::uint16_t number = 0;
    mptn::Header header = mptn::Header::Expedited;
    Bytes data;
    Clock::time_point time;
    int datagrams = 0;  ///< The number of datagrams that carried it.
  };
  enum class Phase {
    Asks,       ///< This side sent the BIND.
    Accepts,    ///< The other side starts, and the BIND has no answer yet.
    Active,
    Ends,       ///< This side sent the UNBIND.
    Answers,    ///< The other side sent the UNBIND.
  };
  struct Session {
    std::unique_ptr<Link> link;
    Phase phase = Phase::Accepts;
    SessionAddress address;
    mptn::Command connect;  ///< The request that started the connection.
    Unit bind;
    Bytes input;            ///< The bytes of the next record.
    Bytes segments;
    Pacer pacer;
    std::vector<Unit> permissions;  ///< They wait until TCP accepts the data.
    std::deque<Waiting> waiting;
    std::uint16_t sent = 0;       ///< The number of the next expedited message.
    std::uint16_t answered = 0;   ///< The number for the next answer on the connection.
    std::uint16_t received = 0;   ///< The same for the other direction.
    std::set<std::uint16_t> early;  ///< The numbers that came in a datagram before.
    std::uint16_t end_number = 0;   ///< The number of the UNBIND from the other side.
    bool tests = false;             ///< The other side answers a test.
    bool over = false;              ///< Remove the session.
  };
  using Units = std::vector<Unit>;

  void reset();
  void start_session(const Unit& bind);
  void answer_bind(Session& session, const Unit& response);
  void transmit(Session& session, const Unit& unit);
  void send_expedited(Session& session, mptn::Header header, Bytes data);
  void send_datagram(const Session& session, Waiting& message);
  void answer_datagram(const mptn::Command& command);

  void use_session(Session& session, Units& units);
  void on_link_end(Session& session, Units& units);
  void on_connect(Session& session, ByteView record, Units& units);
  void on_record(Session& session, ByteView record, Units& units);
  void on_datagram(ByteView data, Units& units);
  void deliver(Session& session, ByteView data, bool expedited, Units& units);
  void end_session(Session& session, Units& units);
  void do_timers(Session& session, Units& units);
  void test_host();

  std::unique_ptr<StreamPort> streams_;
  std::unique_ptr<DatagramPort> datagrams_;
  Options options_;
  AddressSource addresses_;
  AddressSource other_addresses_{false};
  std::map<SessionAddress, Session> sessions_;
  std::vector<std::unique_ptr<Session>> accepted_;  ///< They have no BIND yet.
  std::uint32_t last_suffix_ = 0;
  bool worked_ = false;  ///< True after the first connection.
  Clock::time_point last_news_;
  int tests_ = 0;
  Clock::time_point last_test_;
};

}  // namespace openpcomm::sna
