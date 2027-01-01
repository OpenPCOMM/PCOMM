// SPDX-License-Identifier: AGPL-3.0-only
// The numbers of the frames on a link. SDLC and IEEE 802.2 use the same
// procedure, with a different highest number.
#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>

#include "openpcomm/bytes.h"

namespace openpcomm::sna {

/// Keeps the frames until the partner has them, and counts the frames of the
/// two directions.
class FrameWindow {
 public:
  /// @param modulus  The number after the highest frame number.
  explicit FrameWindow(int modulus) : modulus_(modulus) {}

  /// Go to the state at the start of a connection.
  void reset();
  /// Put data in the send queue.
  void push(Bytes data) { frames_.push_back(std::move(data)); }

  /// Return the number of frames that wait for the partner.
  std::size_t size() const { return frames_.size(); }
  /// Return the number of frames that were sent, but have no acknowledgement.
  int sent() const { return sent_; }
  /// Return the data of a frame.
  /// @param index  The position. The oldest frame has the position 0.
  const Bytes& data(int index) const { return frames_[static_cast<std::size_t>(index)]; }
  /// Return the number of a frame.
  int number(int index) const { return (acknowledged_ + index) % modulus_; }
  /// Return the position of the next frame to send.
  int next() const { return next_; }
  /// Learn that the first frames were sent.
  /// @param count  The number of these frames.
  void set_sent(int count) {
    next_ = count;
    sent_ = std::max(sent_, count);
  }
  /// Send the frames one more time, from the oldest one on.
  void send_again() { next_ = 0; }

  /// Remove the frames that the partner has.
  /// @param next  The number of the next frame that the partner expects.
  /// @return False if this side did not send the frame before it.
  bool acknowledge(int next);
  /// Use the number of a frame of the partner.
  /// @return True if it is the next one.
  bool accept(int number);
  /// Return the number of the next frame that this side expects.
  int expected() const { return expected_; }

 private:
  int modulus_;
  std::deque<Bytes> frames_;
  int sent_ = 0;
  int next_ = 0;
  int acknowledged_ = 0;  ///< The number of the oldest frame.
  int expected_ = 0;
};

}  // namespace openpcomm::sna
