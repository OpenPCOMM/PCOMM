// SPDX-License-Identifier: AGPL-3.0-only
// The pacing of a session: how many requests one side can send before the
// other side permits more. Refer to the public manual GA27-3136-20,
// "SNA Formats", chapter 5.
#pragma once

#include <deque>
#include <optional>

#include "openpcomm/sna_unit.h"

namespace openpcomm::sna {

/// Counts the requests of the two directions of a session.
class Pacer {
 public:
  /// Go to the state at the start of a session.
  /// @param adaptive        True if each permission tells its number of requests.
  /// @param send_window     The number of requests that this side can send for
  ///                        each permission. Zero is no limit, if the pacing is fixed.
  /// @param receive_window  The number for the other side.
  void start(bool adaptive, int send_window, int receive_window);

  /// Return true if this side can send a request now.
  bool may_send() const { return unlimited_ || left_ > 0 || !windows_.empty(); }
  /// Count a request that goes now, and ask for more at the start of a window.
  /// @param request  The request. This function can set its pacing indicator.
  void on_send(Unit& request);
  /// Use a response that has the pacing indicator.
  /// @return The message that the other side must get, if there is one.
  std::optional<Unit> on_response(const Unit& response);
  /// Make the answer to a request that has the pacing indicator. The program
  /// uses each request at once, thus the window is always open.
  Unit permit(const Unit& request) const;

 private:
  bool adaptive_ = false;
  bool unlimited_ = true;
  int send_window_ = 0;
  int receive_window_ = 0;
  int left_ = 0;             ///< The number of requests that remain in this window.
  std::deque<int> windows_;  ///< The next windows.
};

}  // namespace openpcomm::sna
