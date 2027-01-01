// SPDX-License-Identifier: AGPL-3.0-only
// Measures how fast the host answers.
#pragma once

#include <chrono>
#include <optional>

#include "openpcomm/keyboard.h"

namespace openpcomm {

/// Measures the time from a request until the host unlocks the keyboard.
class ResponseTime {
 public:
  using Clock = std::chrono::steady_clock;
  using Time = std::chrono::milliseconds;

  /// Look at the state of the keyboard. Call it after each event.
  /// @param inhibit  The cause of a locked keyboard.
  /// @param now      The time.
  /// @return True if there is a new result.
  bool update(Inhibit inhibit, Clock::time_point now);

  /// Return the number of requests with an answer.
  int count() const { return count_; }
  /// Return the time of the last request.
  Time last() const { return last_; }
  /// Return the longest time.
  Time longest() const { return longest_; }
  /// Return the average time.
  Time average() const { return count_ == 0 ? Time{} : total_ / count_; }

 private:
  std::optional<Clock::time_point> start_;
  int count_ = 0;
  Time last_{}, longest_{}, total_{};
};

}  // namespace openpcomm
