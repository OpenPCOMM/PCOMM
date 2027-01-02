// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_pacing.h"

namespace openpcomm::sna {

namespace {

constexpr std::uint8_t kTypeMask = 0xc0, kUnsolicited = 0x40, kResetAnswer = 0x80, kResetWindow = 0x20;
constexpr std::size_t kMessageSize = 3;
constexpr int kLargestWindow = 0x7fff;
// The window for a partner that asks for no special one.
constexpr int kUsualWindow = 16;

/// Make a pacing message.
/// @param address  The session.
/// @param data     Nothing for fixed pacing, or the type and the window.
Unit make_message(SessionAddress address, Bytes data) {
  Unit out;
  out.address = address;
  out.response = out.pacing = true;
  out.data = std::move(data);
  return out;
}

}  // namespace

void Pacer::start(bool adaptive, int send_window, int receive_window) {
  adaptive_ = adaptive;
  unlimited_ = !adaptive && send_window == 0;
  send_window_ = send_window;
  receive_window_ = receive_window != 0 ? receive_window : kUsualWindow;
  left_ = 0;
  // An adaptive session starts with one request.
  windows_ = {adaptive ? 1 : send_window};
}

void Pacer::on_send(Unit& request) {
  if (unlimited_) {
    return;
  }
  if (left_ == 0 && !windows_.empty()) {
    left_ = windows_.front();
    windows_.pop_front();
    request.pacing = true;
  }
  --left_;
}

std::optional<Unit> Pacer::on_response(const Unit& response) {
  if (!adaptive_ || response.data.size() < kMessageSize) {
    windows_.push_back(send_window_);
    return std::nullopt;
  }
  const std::uint8_t type = response.data[0] & kTypeMask;
  const int window = read16(response.data, 1) & kLargestWindow;
  if (type == kResetAnswer) {
    return std::nullopt;
  }
  if ((response.data[0] & kResetWindow) != 0) {
    left_ = 0;
    windows_.clear();
  }
  if (window != 0) {
    windows_.push_back(window);
  }
  if (type != kUnsolicited) {
    return std::nullopt;
  }
  Bytes data{kResetAnswer};
  append16(data, window);
  return make_message(response.address, std::move(data));
}

Unit Pacer::permit(const Unit& request) const {
  Bytes data;
  if (adaptive_) {
    data.push_back(0);
    append16(data, receive_window_);
  }
  Unit out = make_message(request.address, std::move(data));
  out.sequence = request.sequence;
  out.expedited = adaptive_;
  return out;
}

}  // namespace openpcomm::sna
