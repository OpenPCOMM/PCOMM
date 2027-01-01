// SPDX-License-Identifier: AGPL-3.0-only
// The control of the speed of a transport connection (adaptive rate-based
// flow and congestion control, ARB, in its base mode). The receiver measures
// if the delay of the path increases. The sender then reduces its speed
// before the network loses data.
// Refer to the public manual GA27-3136-20, "SNA Formats", chapter 2, and to
// the public draft "APPN High Performance Routing" (1993), section 7.2.4.4.
#pragma once

#include <chrono>

#include "openpcomm/sna_rtp_packet.h"

namespace openpcomm::sna::rtp {

using Clock = std::chrono::steady_clock;
using Microseconds = std::chrono::microseconds;

/// Measures the delay of the data that arrives.
class RateReceiver {
 public:
  RateReceiver() { set_limits(Microseconds{0}, Microseconds{0}); }
  /// Set the limits from the setup of the other side.
  /// @param low   With a longer delay, the speed must not increase.
  /// @param high  With a longer delay, the speed must decrease.
  void set_limits(Microseconds low, Microseconds high);
  /// The network layer tells that a link has too much data, or a part of
  /// the data is missing.
  /// @param action  The smallest reduction for the next answer.
  void warn(Rate::Action action);
  /// Use a request of the sender.
  /// @param interval  The time from the last request at the sender.
  /// @param now       The time of this request here.
  /// @return The instruction for the sender.
  Rate::Action on_request(Microseconds interval, Clock::time_point now);

 private:
  Microseconds low_{0}, high_{0};
  Microseconds delay_{0};  ///< The sum of the changes of the delay.
  Clock::time_point last_{};
  Rate::Action warning_ = Rate::Action::Normal;
};

/// Calculates when the next packet can go.
class RateSender {
 public:
  /// Start with a part of the speed of the path.
  /// @param capacity  The speed of the slowest link in Kbps.
  void start(std::uint32_t capacity);
  /// Return true if a packet can go now.
  bool may_send(Clock::time_point now) const { return paid_until_ <= now; }
  /// Count a packet that goes now.
  /// @param size  The number of bytes.
  void on_send(std::size_t size, Clock::time_point now);
  /// Use the instruction of the receiver.
  void on_reply(Rate::Action action);
  /// The receiver did not answer.
  void on_timeout();
  /// Return the speed in Kbps.
  std::uint32_t speed() const { return static_cast<std::uint32_t>(speed_); }

 private:
  void reduce(double factor);

  double speed_ = 0;
  double maximum_ = 0;
  bool found_limit_ = false;  ///< The speed of the path is known. Increase it slowly.
  bool limited_ = false;      ///< The data waited for the speed since the last answer.
  Clock::time_point paid_until_{};
};

}  // namespace openpcomm::sna::rtp
