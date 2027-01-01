// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_window.h"

namespace openpcomm::sna {

void FrameWindow::reset() {
  frames_.clear();
  sent_ = next_ = acknowledged_ = expected_ = 0;
}

bool FrameWindow::acknowledge(int next) {
  const int count = (next - acknowledged_ + modulus_) % modulus_;
  if (count > sent_) {
    return false;
  }
  frames_.erase(frames_.begin(), frames_.begin() + count);
  sent_ -= count;
  next_ = std::max(next_ - count, 0);
  acknowledged_ = next;
  return true;
}

bool FrameWindow::accept(int number) {
  if (number != expected_) {
    return false;
  }
  expected_ = (expected_ + 1) % modulus_;
  return true;
}

}  // namespace openpcomm::sna
