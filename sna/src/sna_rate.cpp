// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_rate.h"

#include <algorithm>
#include <utility>

namespace openpcomm::sna::rtp {

using namespace std::chrono_literals;

namespace {

// The program can use a packet some time after it arrives, because it also
// operates the windows. This time is not a delay of the network.
constexpr Microseconds kOwnDelay = 60ms;
// The data that can go at one time. The timer of the program must not reduce
// the speed.
constexpr Microseconds kBurst = 100ms;
constexpr double kMinimum = 32;  // Kbps

}  // namespace

void RateReceiver::set_limits(Microseconds low, Microseconds high) {
  low_ = low + kOwnDelay;
  high_ = std::max(high, low) + kOwnDelay;
}

void RateReceiver::warn(Rate::Action action) { warning_ = std::max(warning_, action); }

Rate::Action RateReceiver::on_request(Microseconds interval, Clock::time_point now) {
  Rate::Action action = Rate::Action::Normal;
  if (last_ != Clock::time_point{}) {
    delay_ += std::chrono::duration_cast<Microseconds>(now - last_) - interval;
    if (delay_ <= low_) {
      // No queue, or a small one.
      delay_ = std::max(delay_, Microseconds{0});
    } else if (delay_ <= high_) {
      action = Rate::Action::Restraint;
    } else {
      // Start a new sum, because the sender reduces its speed now.
      action = delay_ <= 2 * high_   ? Rate::Action::Slowdown1
               : delay_ <= 4 * high_ ? Rate::Action::Slowdown2
                                     : Rate::Action::Critical;
      delay_ = Microseconds{0};
    }
  }
  last_ = now;
  return std::max(action, std::exchange(warning_, Rate::Action::Normal));
}

void RateSender::start(std::uint32_t capacity) {
  constexpr double kFirstPart = 1.0 / 8;
  maximum_ = std::max<double>(capacity, kMinimum);
  speed_ = std::max(maximum_ * kFirstPart, kMinimum);
  found_limit_ = limited_ = false;
}

void RateSender::on_send(std::size_t size, Clock::time_point now) {
  // One bit at 1 Kbps uses 1000 microseconds.
  const double time = static_cast<double>(size) * 8 * 1000 / std::max(speed_, kMinimum);
  paid_until_ = std::max(paid_until_, now - kBurst) + Microseconds(static_cast<Microseconds::rep>(time));
  limited_ = limited_ || paid_until_ > now;
}

/// Decrease the speed.
void RateSender::reduce(double factor) {
  speed_ = std::max(speed_ * factor, kMinimum);
  found_limit_ = true;
}

void RateSender::on_reply(Rate::Action action) {
  switch (action) {
    case Rate::Action::Normal:
      if (limited_) {
        constexpr double kStep = 1.0 / 32;
        speed_ = std::min(maximum_, found_limit_ ? speed_ + maximum_ * kStep : speed_ * 2);
      }
      break;
    case Rate::Action::Restraint: break;
    case Rate::Action::Slowdown1: reduce(0.875); break;
    case Rate::Action::Slowdown2: reduce(0.75); break;
    case Rate::Action::Critical: reduce(0.5); break;
  }
  limited_ = false;
}

void RateSender::on_timeout() { reduce(0.5); }

}  // namespace openpcomm::sna::rtp
