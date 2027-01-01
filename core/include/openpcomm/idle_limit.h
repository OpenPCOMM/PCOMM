// SPDX-License-Identifier: AGPL-3.0-only
// The time limit for a connection that has no application of the host.
#pragma once

#include <chrono>

#include "openpcomm/keyboard.h"

namespace openpcomm {

/// Finds a 3270 connection that nobody uses. The limit has an effect only
/// while the control point owns the screen.
class IdleLimit {
 public:
  using Clock = std::chrono::steady_clock;

  /// Set the limit.
  /// @param time  The time, or 0 for no limit.
  void set(std::chrono::minutes time) { limit_ = time; }

  /// Look at the session.
  /// @param info     The state of the session.
  /// @param changed  True if the host changed the screen.
  /// @param now      The time now.
  /// @return True if the limit ended. Then the count starts again.
  bool ended(const OperatorInfo& info, bool changed, Clock::time_point now) {
    const bool active = changed || info.owner != OperatorInfo::Owner::ControlPoint || !(info == info_);
    if (active || limit_.count() == 0) {
      info_ = info;
      start_ = now;
      return false;
    }
    if (now - start_ < limit_) {
      return false;
    }
    start_ = now;
    return true;
  }

 private:
  std::chrono::minutes limit_{0};
  OperatorInfo info_;
  Clock::time_point start_;
};

}  // namespace openpcomm
