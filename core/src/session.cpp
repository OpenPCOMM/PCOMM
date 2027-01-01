// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session.h"

#include <algorithm>

namespace openpcomm {

void Session::connected(Clock::time_point now) {
  last_traffic_ = last_probe_ = now;
  waiting_.clear();
  trace_.add("The connection is open.");
  on_connected();
}

void Session::disconnected() {
  waiting_.clear();
  trace_.add("The connection ended.");
  on_disconnected();
}

void Session::receive(ByteView data, Clock::time_point now) {
  last_traffic_ = now;
  trace_.add(TraceEntry::Kind::Received, data);
  telnet().receive(data);
  do_waiting_keys();
}

Bytes Session::take_output() {
  Bytes data = telnet().take_output();
  for (const Bytes& secret : telnet().take_secrets()) {
    trace_.hide(secret);
  }
  trace_.add(TraceEntry::Kind::Sent, data);
  return data;
}

void Session::hide_passwords(const FieldScreen& screen) {
  if (trace_.enabled()) {
    for (const Bytes& word : screen.hidden_text()) {
      trace_.hide(word);
    }
  }
}

bool Session::tick(Clock::time_point now) {
  if (keep_alive_.method == KeepAlive::Method::None ||
      now - std::max(last_traffic_, last_probe_) < keep_alive_.interval) {
    return true;
  }
  if (keep_alive_.method == KeepAlive::Method::NoOperation) {
    telnet().send_command(tn::kNop);
  } else {
    if (telnet().timing_mark_pending() && last_traffic_ < last_probe_) {
      return false;
    }
    telnet().send_timing_mark();
  }
  last_probe_ = now;
  return true;
}

void Session::key(Key key) {
  // Reset and the interrupt keys must operate while the host works.
  if (key == Key::Reset) {
    waiting_.clear();
  }
  const bool urgent = key == Key::Reset || key == Key::Attention || key == Key::SysReq ||
                      key == Key::TestRequest;
  if (!urgent && must_wait()) {
    keep(key);
  } else {
    do_key(key);
  }
}

void Session::type(char32_t character) {
  if (!must_wait()) {
    do_type(character);
  } else {
    keep(character);
  }
}

/// Keep a key or a character until the host unlocks the keyboard.
void Session::keep(std::variant<Key, char32_t> item) {
  if (keeps_keys() && waiting_.size() < kMaxWaitingKeys) {
    waiting_.push_back(item);
  }
}

void Session::mouse(const MouseEvent& event) {
  if (event.button == MouseEvent::Button::Left && event.action != MouseEvent::Action::Release) {
    point(event.position);
  }
}

/// Do the keys that the user typed while the host worked.
void Session::do_waiting_keys() {
  while (!waiting_.empty() && !must_wait()) {
    const auto item = waiting_.front();
    waiting_.pop_front();
    if (const Key* key = std::get_if<Key>(&item)) {
      do_key(*key);
    } else {
      do_type(std::get<char32_t>(item));
    }
  }
}

}  // namespace openpcomm
