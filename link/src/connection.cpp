// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/connection.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

Connection::Connection(std::unique_ptr<Link> link, std::unique_ptr<Session> session, bool auto_reconnect)
    : link_(std::move(link)), session_(std::move(session)), auto_reconnect_(auto_reconnect) {}

void Connection::connect() {
  disconnect();
  wanted_ = true;
  wait_ = kFirstWait;
  error_.clear();
  link_->open();
}

void Connection::disconnect() {
  const bool was_open = last_state_ == LinkState::Open;
  wanted_ = false;
  link_->close();
  last_state_ = LinkState::Closed;
  if (was_open) {
    session_->disconnected();
  }
}

/// Plan the next try after the connection was lost.
/// @param now    The time.
/// @param error  The cause.
void Connection::on_lost(Clock::time_point now, std::string error) {
  error_ = std::move(error);
  wanted_ = auto_reconnect_ && link_->can_retry();
  next_try_ = now + wait_;
  wait_ = std::min(wait_ * 2, kLongestWait);
}

/// Send the output of the session. A file transfer makes more output while
/// the network accepts it.
/// @return True if there was output.
bool Connection::send() {
  // The limit of the parts keeps the window active.
  constexpr int kParts = 16;
  constexpr std::size_t kPart = 16 * 1024;
  bool sent = false;
  for (int i = 0; i < kParts; ++i) {
    if (link_->unsent() == 0) {
      session_->send_transfer_data(kPart);
    }
    const Bytes output = session_->take_output();
    if (output.empty()) {
      break;
    }
    link_->send(output);
    sent = true;
  }
  return sent;
}

bool Connection::run(Clock::time_point now) {
  if (!wanted_) {
    return false;
  }
  if (link_->state() == LinkState::Failed && last_state_ == LinkState::Failed) {
    if (now >= next_try_) {
      link_->open();
      last_state_ = link_->state();
      return true;
    }
    return false;
  }
  const Bytes data = link_->poll();
  bool changed = false;
  const LinkState state = link_->state();
  // The data can arrive together with the end of the connection.
  const bool opened = last_state_ != LinkState::Open && (state == LinkState::Open || !data.empty());
  if (opened) {
    error_.clear();
    session_->connected(now);
    changed = true;
  }
  if (!data.empty()) {
    wait_ = kFirstWait;
    session_->receive(data, now);
    changed = true;
  }
  if (state == LinkState::Open) {
    const bool alive = session_->tick(now);
    changed = send() || changed;
    last_state_ = state;
    if (!alive) {
      link_->close();
      session_->disconnected();
      last_state_ = LinkState::Closed;
      on_lost(now, "The host does not answer.");
      if (wanted_) {
        link_->open();
      }
      changed = true;
    }
  } else if (state == LinkState::Failed) {
    if (opened || last_state_ == LinkState::Open) {
      session_->disconnected();
    }
    last_state_ = state;
    std::string error = link_->error();
    if (session_->host_wants_tls()) {
      error += " The host asked for a secure connection. Select one in the link parameters.";
    }
    on_lost(now, std::move(error));
    changed = true;
  } else {
    changed = changed || state != last_state_;
    last_state_ = state;
  }
  return changed;
}

}  // namespace openpcomm
