// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session.h"

#include <algorithm>
#include <utility>

#include "openpcomm/utf8.h"

namespace openpcomm {

void Session::connected(Clock::time_point now) {
  undo_.reset();
  last_traffic_ = last_probe_ = now;
  waiting_.clear();
  trace_.add("The connection is open.");
  on_connected();
}

void Session::disconnected() {
  undo_.reset();
  waiting_.clear();
  trace_.add("The connection ended.");
  on_disconnected();
}

void Session::receive(ByteView data, Clock::time_point now) {
  undo_.reset();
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
    use_key(key);
  }
}

void Session::type(char32_t character) {
  if (!must_wait()) {
    use_character(character);
  } else {
    keep(character);
  }
}

/// Do a key and tell the listener.
void Session::use_key(Key key) {
  if (listener_ != nullptr) {
    listener_->before_key(*this, key);
  }
  do_key(key);
  if (listener_ != nullptr) {
    listener_->after_input(*this);
  }
}

/// Type a character and tell the listener.
void Session::use_character(char32_t character) {
  if (listener_ != nullptr) {
    listener_->before_type(*this, character);
  }
  do_type(character);
  if (listener_ != nullptr) {
    listener_->after_input(*this);
  }
}

/// Keep a key or a character until the host unlocks the keyboard.
void Session::keep(std::variant<Key, char32_t> item) {
  if (keeps_keys() && waiting_.size() < kMaxWaitingKeys) {
    waiting_.push_back(item);
  }
}

// ---------------------------------------------------------------------------
// The edit functions

namespace {

/// Take the next character of a text that a user can paste. An end of a line
/// is always a new line character.
/// @param text  The text. The function removes the character.
/// @return 0 for a control character, which has no function.
char32_t take_pasted(std::string_view& text) {
  const char32_t character = take_utf8(text);
  if (character == U'\r') {
    if (text.starts_with('\n')) {
      text.remove_prefix(1);
    }
    return U'\n';
  }
  const bool control = character < 0x20 || (character >= 0x7f && character <= 0x9f);
  return control && character != U'\n' && character != U'\t' ? 0 : character;
}

}  // namespace

std::size_t Session::paste(std::string_view text, const PasteRules& rules, const std::optional<Block>& area) {
  const std::size_t size = text.size();
  // The last end of a line is not one more line.
  if (text.ends_with('\n')) {
    text.remove_suffix(1);
  }
  if (text.ends_with('\r')) {
    text.remove_suffix(1);
  }
  std::size_t used = 0;
  if (FieldScreen* const screen = editable_screen()) {
    undo_ = Undo{screen->codes(), screen->cursor()};
    if (rules.flow == PasteRules::Flow::Fields) {
      used = paste_fields(*screen, text);
    } else {
      const int column = screen->cursor() % screen->columns();
      const int row = screen->cursor() / screen->columns();
      used = area ? paste_rows(*screen, text, rules, *area, area->column)
                  : paste_rows(*screen, text, rules, {row, 0, screen->rows() - row, screen->columns()}, column);
    }
  } else {
    // The listener learns about the paste from the program.
    SessionListener* const listener = std::exchange(listener_, nullptr);
    used = type_text(text);
    listener_ = listener;
  }
  return used == text.size() ? size : used;
}

std::size_t Session::type_text(std::string_view text) {
  const std::size_t size = text.size();
  while (!text.empty() && info().inhibit == Inhibit::None) {
    switch (const char32_t character = take_pasted(text)) {
      case 0: break;
      case U'\n': key(next_line_key()); break;
      case U'\t': type(pasted_tab()); break;
      default: type(character); break;
    }
  }
  return size - text.size();
}

/// Type a character at a position.
/// @return False if the session did not accept it.
bool Session::type_at(int position, char32_t character) {
  if (screen().cursor() != position) {
    move_to(position);
  }
  // The field before can have an error, for example if it is not full.
  if (info().inhibit != Inhibit::None) {
    return false;
  }
  do_type(character);
  const Inhibit inhibit = info().inhibit;
  // The last character of a field can send the screen to the host.
  return inhibit == Inhibit::None || inhibit == Inhibit::Wait;
}

/// Paste lines below each other.
/// @param area          The positions that can get text.
/// @param first_column  The column of the first line, and of each new line.
/// @return The number of bytes that the screen has.
std::size_t Session::paste_rows(FieldScreen& screen, std::string_view text, const PasteRules& rules,
                                const Block& area, int first_column) {
  const std::size_t size = text.size();
  const int start = screen.cursor();
  const int bottom = std::min(area.row + area.rows, screen.rows());
  const int right = std::min(area.column + area.columns, screen.columns());
  int row = area.row, column = first_column;
  bool typed = false;
  std::optional<char32_t> lost;  // The first character that had no input position.
  while (!text.empty() && row < bottom) {
    std::string_view rest = text;
    char32_t character = take_pasted(rest);
    if (character == U'\n') {
      ++row;
      column = first_column;
    } else if (character != 0) {
      if (column >= right && rules.wrap) {
        column = area.column;
        if (++row == bottom) {
          break;
        }
      }
      character = character == U'\t' ? U' ' : character;
      const int position = row * screen.columns() + column;
      if (column < right && screen.accepts(position)) {
        if (must_wait() || !type_at(position, character)) {
          break;
        }
        typed = true;
      } else if (character != U' ') {
        if (rules.stop_at_protected) {
          break;
        }
        lost = lost.value_or(character);
      }
      ++column;
    }
    text = rest;
  }
  if (!typed && lost && !screen.accepts(start)) {
    // Nothing changed. Show the error that the keyboard gives.
    do_type(*lost);
    return 0;
  }
  return size - text.size();
}

/// Paste text from field to field.
/// @return The number of bytes that the screen has.
std::size_t Session::paste_fields(FieldScreen& screen, std::string_view text) {
  const std::size_t size = text.size();
  // The position for the next character. No value is the end of the screen.
  std::optional<int> position = screen.cursor();
  if (!screen.accepts(*position)) {
    position = screen.field_after(*position);
  }
  int last = screen.cursor();  // A position in the field of the last character.
  while (!text.empty() && position && !must_wait()) {
    std::string_view rest = text;
    const char32_t character = take_pasted(rest);
    if (character == U'\n' || character == U'\t') {
      // At the end of a full field, the cursor is already in the next one.
      position = last = screen.field_after(last).value_or(screen.size());
      if (last == screen.size()) {
        position.reset();
      }
    } else if (character != 0) {
      if (!type_at(*position, character)) {
        break;
      }
      last = *position;
      const int next = last + 1;
      position = next < screen.size() && screen.accepts(next) ? next : screen.field_after(last);
    }
    text = rest;
  }
  return size - text.size();
}

bool Session::erase(const Block& block) {
  FieldScreen* const screen = editable_screen();
  if (screen == nullptr) {
    return false;
  }
  Undo before{screen->codes(), screen->cursor()};
  if (!screen->erase(block)) {
    return false;
  }
  undo_ = std::move(before);
  return true;
}

void Session::undo() {
  FieldScreen* const screen = editable_screen();
  if (undo_ && screen != nullptr) {
    screen->restore(undo_->codes);
    move_to(undo_->cursor);
    undo_.reset();
  }
}

void Session::mouse(const MouseEvent& event) {
  const int cursor = screen().cursor();
  do_mouse(event);
  if (listener_ != nullptr) {
    listener_->after_mouse(*this, cursor);
    listener_->after_input(*this);
  }
}

void Session::do_mouse(const MouseEvent& event) {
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
      use_key(*key);
    } else {
      use_character(std::get<char32_t>(item));
    }
  }
}

}  // namespace openpcomm
