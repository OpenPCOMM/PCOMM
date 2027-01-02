// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/host_session.h"

#include <algorithm>
#include <utility>

#include "openpcomm/bidi.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

void HostSession::connected(Clock::time_point now) {
  undo_.reset();
  last_traffic_ = last_probe_ = now;
  waiting_.clear();
  trace_.add("The connection is open.");
  on_connected();
}

void HostSession::disconnected() {
  undo_.reset();
  waiting_.clear();
  trace_.add("The connection ended.");
  if (is_transferring()) {
    transfer_->lose("The connection ended.");
  }
  on_disconnected();
}

void HostSession::receive(ByteView data, Clock::time_point now) {
  undo_.reset();
  bidi_keyboard_.forget();
  last_traffic_ = now;
  trace_.add(TraceEntry::Kind::Received, data);
  telnet().receive(data);
  do_waiting_keys();
  check_command();
}

Bytes HostSession::take_output() {
  Bytes data = telnet().take_output();
  for (const Bytes& secret : telnet().take_secrets()) {
    trace_.hide(secret);
  }
  trace_.add(TraceEntry::Kind::Sent, data);
  return data;
}

void HostSession::hide_passwords(const FieldScreen& screen) {
  if (trace_.enabled()) {
    for (const Bytes& word : screen.hidden_text()) {
      trace_.hide(word);
    }
  }
}

bool HostSession::tick(Clock::time_point now) {
  if (is_transferring()) {
    transfer_->tick(now);
  }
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

void HostSession::key(Key key) {
  if (is_transferring()) {
    return;
  }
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

void HostSession::type(char32_t character) {
  if (is_transferring()) {
    return;
  }
  if (!must_wait()) {
    use_character(character);
  } else {
    keep(character);
  }
}

/// Return the screen if the user types Arabic or Hebrew on it, or nullptr.
FieldScreen* HostSession::bidi_screen() {
  FieldScreen* const screen = is_transferring() ? nullptr : editable_screen();
  return screen != nullptr && screen->codepage().right_to_left() ? screen : nullptr;
}

/// Do a key and tell the listener.
void HostSession::use_key(Key key) {
  // The command of a transfer is not the input of the user.
  SessionListener* const listener = is_transferring() ? nullptr : listener_;
  if (listener != nullptr) {
    listener->before_key(*this, key);
  }
  if (FieldScreen* const screen = bidi_screen()) {
    bidi_keyboard_.key(*screen, key);
  } else {
    do_key(key);
  }
  if (listener != nullptr) {
    listener->after_input(*this);
  }
}

/// Type a character and tell the listener.
void HostSession::use_character(char32_t character) {
  SessionListener* const listener = is_transferring() ? nullptr : listener_;
  if (listener != nullptr) {
    listener->before_type(*this, character);
  }
  if (FieldScreen* const screen = bidi_screen()) {
    bidi_keyboard_.type(*screen, character);
  } else {
    do_type(character);
  }
  if (listener != nullptr) {
    listener->after_input(*this);
  }
}

/// Keep a key or a character until the host unlocks the keyboard.
void HostSession::keep(std::variant<Key, char32_t> item) {
  if (keeps_keys() && waiting_.size() < kMaxWaitingKeys) {
    waiting_.push_back(item);
  }
}

// ---------------------------------------------------------------------------
// File transfer

bool HostSession::start_transfer(std::unique_ptr<FileTransfer> transfer) {
  if (is_transferring()) {
    return false;
  }
  take_transfer();
  undo_.reset();
  waiting_.clear();
  transfer_ = std::move(transfer);
  if (!attach(*transfer_)) {
    transfer_.reset();
    return false;
  }
  return true;
}

std::unique_ptr<FileTransfer> HostSession::take_transfer() {
  if (transfer_ == nullptr || is_transferring()) {
    return nullptr;
  }
  detach();
  return std::move(transfer_);
}

void HostSession::type_command(std::string_view command, bool clear) {
  // Text that is after the cursor must not become a part of the command.
  waiting_.push_back(clear ? Key::Clear : Key::EraseEndOfField);
  for (const char character : command) {
    waiting_.push_back(static_cast<char32_t>(static_cast<unsigned char>(character)));
  }
  waiting_.push_back(Key::Enter);
  do_waiting_keys();
  check_command();
}

/// End the transfer if the screen did not accept its command.
void HostSession::check_command() {
  if (!is_transferring() || transfer_->state() != FileTransfer::State::Waiting) {
    return;
  }
  const Inhibit inhibit = info().inhibit;
  if (inhibit == Inhibit::ProtectedField || inhibit == Inhibit::NumericOnly || inhibit == Inhibit::FieldFull ||
      inhibit == Inhibit::WrongSet || inhibit == Inhibit::NotSupported) {
    waiting_.clear();
    transfer_->lose("The command for the transfer does not fit at the cursor. Go to the command line of the host.");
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

/// Arabic or Hebrew text in the order of the columns.
struct ColumnText {
  std::string text;
  /// For each character of `text`, and for its end: the number of bytes in
  /// `text` and in the text of the user before it.
  std::vector<std::pair<std::size_t, std::size_t>> places{{0, 0}};

  /// @param source         The text in the order in which a person reads it.
  /// @param page           The code page of the host.
  /// @param right_to_left  The direction of the screen.
  ColumnText(std::string_view source, const CodePage& page, bool right_to_left) {
    const std::size_t size = source.size();
    while (!source.empty()) {
      std::u32string line;
      char32_t end = 0;
      std::vector<std::size_t> used;  // The end of each character in the source.
      while (!source.empty() && end == 0) {
        const char32_t character = take_pasted(source);
        if (character == U'\n' || character == U'\t') {
          end = character;
        } else if (character != 0) {
          line.push_back(character);
          used.push_back(size - source.size());
        }
      }
      // Lam and Alef can become one character, thus the line can be shorter.
      const std::u32string columns = screen_text(line, page, right_to_left);
      for (std::size_t i = 0; i < columns.size(); ++i) {
        append_utf8(text, columns[i]);
        places.emplace_back(text.size(), i + 1 == columns.size() ? used.back() : used[i]);
      }
      if (end != 0) {
        append_utf8(text, end);
        places.emplace_back(text.size(), size - source.size());
      }
    }
    places.back().second = size;
  }

  /// Return the number of bytes of the user for a number of bytes in `text`.
  std::size_t source_size(std::size_t used) const {
    return std::ranges::lower_bound(places, used, {}, &std::pair<std::size_t, std::size_t>::first)->second;
  }
};

}  // namespace

std::size_t HostSession::paste(std::string_view text, const PasteRules& rules, const std::optional<Block>& area) {
  if (is_transferring()) {
    return 0;
  }
  const std::size_t size = text.size();
  // The last end of a line is not one more line.
  if (text.ends_with('\n')) {
    text.remove_suffix(1);
  }
  if (text.ends_with('\r')) {
    text.remove_suffix(1);
  }
  std::size_t used = 0;
  std::optional<ColumnText> columns;
  if (const FieldScreen* const screen = bidi_screen()) {
    bidi_keyboard_.forget();
    columns.emplace(text, screen->codepage(), this->screen().right_to_left());
  }
  const std::string_view source = std::exchange(text, columns ? std::string_view(columns->text) : text);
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
  used = columns ? columns->source_size(used) : used;
  return used == source.size() ? size : used;
}

std::size_t HostSession::type_text(std::string_view text) {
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
bool HostSession::type_at(int position, char32_t character) {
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

/// Return the position after a pasted character.
/// @param position  The position where the user typed it.
int HostSession::after_pasted(const FieldScreen& screen, int position) {
  if (!screen.has_double_byte()) {
    return position + 1;
  }
  // The screen can put a shift code before the character, or the character
  // can go after one. A two-byte character uses two positions.
  const std::vector<CellPart> parts = screen.cell_parts();
  const auto is = [&parts](int at, CellPart part) { return at < static_cast<int>(parts.size()) && parts[at] == part; };
  while (is(position, CellPart::ShiftOut) || is(position, CellPart::ShiftIn)) {
    ++position;
  }
  return position + (is(position, CellPart::Left) ? 2 : 1);
}

/// Paste lines below each other.
/// @param area          The positions that can get text.
/// @param first_column  The column of the first line, and of each new line.
/// @return The number of bytes that the screen has.
std::size_t HostSession::paste_rows(FieldScreen& screen, std::string_view text, const PasteRules& rules,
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
      int next = column + 1;
      if (column < right && screen.accepts(position)) {
        if (must_wait() || !type_at(position, character)) {
          break;
        }
        typed = true;
        next = column + after_pasted(screen, position) - position;
      } else if (character != U' ') {
        if (rules.stop_at_protected) {
          break;
        }
        lost = lost.value_or(character);
      }
      column = next;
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
std::size_t HostSession::paste_fields(FieldScreen& screen, std::string_view text) {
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
      const int next = after_pasted(screen, last);
      position = next < screen.size() && screen.accepts(next) ? next : screen.field_after(last);
    }
    text = rest;
  }
  return size - text.size();
}

bool HostSession::erase(const Block& block) {
  FieldScreen* const screen = editable_screen();
  if (screen == nullptr || is_transferring()) {
    return false;
  }
  Undo before{screen->codes(), screen->cursor()};
  if (!screen->erase(block)) {
    return false;
  }
  undo_ = std::move(before);
  return true;
}

void HostSession::undo() {
  FieldScreen* const screen = editable_screen();
  if (undo_ && screen != nullptr && !is_transferring()) {
    screen->restore(undo_->codes);
    move_to(undo_->cursor);
    undo_.reset();
  }
}

void HostSession::mouse(const MouseEvent& event) {
  if (is_transferring()) {
    return;
  }
  const int cursor = screen().cursor();
  do_mouse(event);
  if (listener_ != nullptr) {
    listener_->after_mouse(*this, cursor);
    listener_->after_input(*this);
  }
}

void HostSession::do_mouse(const MouseEvent& event) {
  if (event.button == MouseEvent::Button::Left && event.action != MouseEvent::Action::Release) {
    point(event.position);
  }
}

/// Do the keys that the user typed while the host worked.
void HostSession::do_waiting_keys() {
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
