// SPDX-License-Identifier: AGPL-3.0-only
// Moves bytes between a link and a session, and connects again after an error.
#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "openpcomm/link.h"
#include "openpcomm/session.h"

namespace openpcomm {

/// One session and its link. The owner calls run() again and again.
class Connection {
 public:
  using Clock = Session::Clock;

  /// @param link            The link to use.
  /// @param session         The session to use.
  /// @param auto_reconnect  True to connect again after an error.
  Connection(std::unique_ptr<Link> link, std::unique_ptr<Session> session, bool auto_reconnect);

  /// Start the connection.
  void connect();
  /// End the connection. It does not start again.
  void disconnect();
  /// Move the data that is ready.
  /// @param now  The time.
  /// @return True if the session or the state changed.
  bool run(Clock::time_point now);

  Session& session() { return *session_; }
  const Session& session() const { return *session_; }
  /// Return the state of the link.
  LinkState state() const { return link_->state(); }
  /// Return true if the user wants a connection. It can be lost at this time.
  bool wanted() const { return wanted_; }
  /// Return the text of the last error. It is empty while the link is open.
  const std::string& error() const { return error_; }
  /// Set if the connection starts again after an error.
  void set_auto_reconnect(bool enabled) { auto_reconnect_ = enabled; }

  /// The wait before the first new try. It becomes two times longer after
  /// each try, until the longest wait.
  static constexpr std::chrono::seconds kFirstWait{1};
  static constexpr std::chrono::seconds kLongestWait{60};

 private:
  bool send();
  void on_lost(Clock::time_point now, std::string error);

  std::unique_ptr<Link> link_;
  std::unique_ptr<Session> session_;
  bool auto_reconnect_;
  bool wanted_ = false;
  LinkState last_state_ = LinkState::Closed;
  std::string error_;
  std::chrono::seconds wait_ = kFirstWait;
  Clock::time_point next_try_{};
};

}  // namespace openpcomm
