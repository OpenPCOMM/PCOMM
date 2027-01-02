// SPDX-License-Identifier: AGPL-3.0-only
// The part of a node of type 2.1 that starts and ends the sessions between
// programs (LU 6.2).
// Refer to the public manuals SC31-6808, "SNA LU 6.2 Reference: Peer
// Protocols", and GA27-3136-20, "SNA Formats".
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/sna_carrier.h"
#include "openpcomm/sna_peer_session.h"

namespace openpcomm::sna {

/// The owner of a node of type 2.1 gets its news.
class PeerNodeUser {
 public:
  virtual ~PeerNodeUser() = default;
  /// The partner starts a conversation.
  /// @param name  The name of the program.
  /// @return The program, or nullptr to refuse.
  virtual Program* on_attach(PeerSession& session, ByteView name) = 0;
  /// A session ended, or did not start.
  /// @param session  The session, or nullptr if it did not start.
  /// @param mode     The name of its properties.
  /// @param cause    The sense data, or kNoSense.
  virtual void on_session_end(const PeerSession* session, const std::string& mode, std::uint32_t cause) = 0;
  /// Use a message of a session that is not of the type LU 6.2.
  virtual void on_other_unit(const Unit& unit) = 0;
  /// The partner accepted the number of sessions.
  /// @param count  The number, or zero if the partner refused.
  virtual void on_limits(int count) { static_cast<void>(count); }
};

/// The names of the session properties with a fixed function.
inline constexpr const char *kServiceMode = "SNASVCMG", *kControlMode = "CPSVCMG", *kServerMode = "CPSVRMGR";

/// The sessions between this node and the next one.
class PeerNode : private PeerSessionUser, private Program {
 public:
  struct Options {
    std::string name;      ///< The complete name of this unit, for example NET.NAME.
    std::string partner;   ///< The complete name of the unit of the host.
    bool adaptive = true;  ///< Use pacing with a variable window.
    std::size_t longest = 1024;  ///< The longest request unit.
    bool network = false;  ///< The node is in an APPN network. A BIND then has the route.
  };

  /// @param carrier  The path to the next node.
  /// @param options  The settings.
  /// @param user     The owner. It must live longer than this object.
  PeerNode(std::unique_ptr<Carrier> carrier, Options options, PeerNodeUser& user);

  void open() { carrier_->open(); }
  /// End the connection and all sessions.
  void close();
  /// Do the work that is possible now.
  void run();
  Carrier& carrier() { return *carrier_; }
  const Carrier& carrier() const { return *carrier_; }

  /// Send a message on a session that this side starts. The node starts the
  /// session if there is none.
  /// @param mode  The name of the session properties.
  void send(const std::string& mode, PeerSession::Message message);
  /// Tell the partner the number of sessions (CNOS).
  /// @param mode     The name of the session properties.
  /// @param count    The number of sessions.
  /// @param winners  The number of sessions that this side starts.
  void set_limits(const std::string& mode, int count, int winners);
  /// Return the number of sessions that operate.
  std::size_t sessions() const { return sessions_.size(); }

 private:
  /// A session that waits for the response to its BIND.
  struct Started {
    PeerBind bind;
    std::vector<PeerSession::Message> messages;
  };

  void transmit(Unit unit) override { carrier_->send(unit); }
  Program* on_attach(PeerSession& session, ByteView name) override;
  void on_record(PeerSession& session, int id, ByteView data) override;
  void on_end(PeerSession& session, std::uint32_t cause) override;

  void receive(const Unit& unit);
  void on_bind(const Unit& unit);
  void on_bind_response(const Unit& unit);
  void on_unbind(const Unit& unit);
  void drop_sessions(std::uint32_t cause);
  std::size_t longest() const;

  std::unique_ptr<Carrier> carrier_;
  Options options_;
  PeerNodeUser& user_;
  std::map<SessionAddress, Started> started_;
  std::map<SessionAddress, std::unique_ptr<PeerSession>> sessions_;
  /// The sessions that ended while one of their functions operates.
  std::vector<std::unique_ptr<PeerSession>> ended_;
  int limit_ = 0;             ///< The number of sessions from the last answer.
  bool asks_limits_ = false;  ///< This side waits for the answer.
};

}  // namespace openpcomm::sna
