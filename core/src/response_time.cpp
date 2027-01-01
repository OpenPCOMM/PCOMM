// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/response_time.h"

#include <algorithm>

namespace openpcomm {

bool ResponseTime::update(Inhibit inhibit, Clock::time_point now) {
  if (inhibit == Inhibit::Wait || inhibit == Inhibit::System) {
    start_ = start_.value_or(now);
    return false;
  }
  const auto start = start_;
  start_.reset();
  // If the connection ended, there was no answer.
  if (!start || inhibit == Inhibit::NotConnected) {
    return false;
  }
  last_ = std::chrono::duration_cast<Time>(now - *start);
  longest_ = std::max(longest_, last_);
  total_ += last_;
  ++count_;
  return true;
}

}  // namespace openpcomm
