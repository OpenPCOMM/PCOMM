// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session_vt.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "dmodemctl.h"

namespace openpcomm {

namespace {

/// Return the terminal types for Telnet, the best one first.
/// @param machine  The machine.
std::vector<std::string> terminal_types(const VtMachine& machine) {
  std::string name = dmc_vt_profile_term(machine.engine_id);
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  std::vector<std::string> out = {name};
  // The official name is different. All hosts know the VT100.
  for (const char* other : {dmc_vt_profile_telnet(machine.engine_id), "VT100"}) {
    if (std::ranges::count(out, other) == 0 && machine.level != VtKeyboard::Level::Vt52) {
      out.emplace_back(other);
    }
  }
  return out;
}

}  // namespace

SessionVt::SessionVt(Options options)
    : options_(std::move(options)),
      screen_(options_.terminal),
      telnet_({terminal_types(VtMachine::find(options_.terminal.machine)), options_.terminal.size},
              [this](ByteView text) { on_text(text); }) {}

void SessionVt::on_connected() {
  telnet_.reset();
  telnet_.resize(options_.terminal.size);
  screen_.reset();
  compose_.cancel();
  held_text_.clear();
  detector_.take();
  line_.clear();
  held_ = false;
  connected_ = true;
}

void SessionVt::on_disconnected() {
  connected_ = false;
  detector_.take();
  if (held_) {
    toggle_hold();
  }
}

OperatorInfo SessionVt::info() const {
  OperatorInfo out;
  out.row = screen_.cursor() / screen_.columns() + 1;
  out.column = screen_.cursor() % screen_.columns() + 1;
  out.owner = connected_ ? OperatorInfo::Owner::Text : OperatorInfo::Owner::None;
  out.inhibit = !connected_ ? Inhibit::NotConnected : held_ ? Inhibit::Hold : Inhibit::None;
  out.scrolled = screen_.scrolled();
  out.compose = compose_.active();
  out.editing = screen_.editing();
  out.insert = out.editing && screen_.inserting();
  return out;
}

bool SessionVt::take_alarm() {
  const bool bell = screen_.take_bell();
  return std::exchange(alarm_, false) || bell;
}

std::string SessionVt::take_printed() {
  const std::string text = screen_.take_printed();
  return options_.host_printing ? text : "";
}

// ---------------------------------------------------------------------------
// Data from the host

/// Use text from the host. A file transfer gets it before the screen.
void SessionVt::on_text(ByteView text) {
  if (stream_ != nullptr && !stream_->finished()) {
    stream_->receive(text);
  } else if (detector_.request() != ZmodemDetector::Request::None) {
    detector_.add(text);
  } else if (options_.find_transfers) {
    Bytes rest(text.begin(), text.end());
    detector_.examine(rest);
    show_or_hold(rest);
  } else {
    show_or_hold(text);
  }
}

/// Show text, or keep it while Hold Screen is on.
void SessionVt::show_or_hold(ByteView text) {
  if (held_) {
    held_text_.insert(held_text_.end(), text.begin(), text.end());
  } else {
    show(text);
  }
}

/// Show text and send the answers of the terminal.
void SessionVt::show(ByteView text) {
  const ScreenSize before = screen_.screen_size();
  screen_.write(text);
  if (screen_.screen_size() != before) {
    telnet_.resize(screen_.screen_size());
  }
  send_replies();
}

/// Send the answers of the terminal.
void SessionVt::send_replies() {
  if (const Bytes reply = screen_.take_replies(); !reply.empty() && connected_) {
    telnet_.send(reply);
  }
}

/// Stop the display, or show the text that came after it stopped. The host
/// gets XOFF and XON, thus it does not send too much text.
void SessionVt::toggle_hold() {
  constexpr std::uint8_t kXoff = 0x13, kXon = 0x11;
  held_ = !held_;
  if (connected_) {
    telnet_.send(Bytes{held_ ? kXoff : kXon});
  }
  if (!held_) {
    show(std::exchange(held_text_, {}));
  }
}

// ---------------------------------------------------------------------------
// File transfer

bool SessionVt::attach(FileTransfer& transfer) {
  stream_ = dynamic_cast<StreamTransfer*>(&transfer);
  if (stream_ == nullptr || !connected_) {
    stream_ = nullptr;
    return false;
  }
  if (held_) {
    toggle_hold();
  }
  send_line({});
  if (const Bytes first = detector_.take(); !first.empty()) {
    stream_->receive(first);
  } else if (const std::string& command = stream_->command(); !command.empty()) {
    Bytes line(command.begin(), command.end());
    line.push_back('\r');
    telnet_.send(line);
  }
  return true;
}

void SessionVt::detach() {
  if (StreamTransfer* const stream = std::exchange(stream_, nullptr)) {
    show_or_hold(stream->take_rest());
  }
}

void SessionVt::send_transfer_data(std::size_t size) {
  if (stream_ != nullptr && connected_) {
    telnet_.send_file_data(stream_->take_output(size));
  }
}

void SessionVt::refuse_transfer() {
  // Five CAN stop a ZMODEM program. The other bytes remove them from the
  // input of a program that does not know ZMODEM.
  constexpr std::size_t kCancels = 8, kBackspaces = 10;
  if (!detector_.take().empty() && connected_) {
    Bytes stop(kCancels, 0x18);
    stop.insert(stop.end(), kBackspaces, 0x08);
    telnet_.send(stop);
  }
}

// ---------------------------------------------------------------------------
// The keyboard

/// Return the keyboard with the modes of this moment.
VtKeyboard SessionVt::keys() const {
  VtKeyboard out;
  out.modes = screen_.key_modes();
  out.modes.backspace_is_delete = options_.backspace_is_delete;
  return out;
}

/// Send the bytes of a key. Show them if the host does not.
void SessionVt::send(ByteView data) {
  if (data.empty()) {
    return;
  }
  screen_.scroll_to_end();
  if (telnet_.line_mode()) {
    edit_line(data);
    return;
  }
  // The host can stop the line mode before the user completes a line.
  send_line({});
  telnet_.send(data);
  if (telnet_.local_echo()) {
    show_local(data);
  }
}

/// Show characters that the host does not echo.
void SessionVt::show_local(ByteView data) {
  screen_.write(data);
  screen_.take_replies();
}

/// Send the line that the user typed.
/// @param end  The bytes that go after the line.
void SessionVt::send_line(ByteView end) {
  Bytes data;
  for (const Bytes& character : std::exchange(line_, {})) {
    append(data, character);
  }
  // The line can be a password.
  trace().hide(data);
  append(data, end);
  if (!data.empty()) {
    telnet_.send(data);
  }
}

/// Use a key for a host that reads complete lines. Such a host does not
/// know Backspace, and it needs CR LF at the end of the line.
/// @param data  The bytes of the key.
void SessionVt::edit_line(ByteView data) {
  constexpr std::uint8_t kBackspace = 0x08, kReturn = 0x0d, kSpace = 0x20, kDelete = 0x7f;
  static constexpr std::uint8_t kLineEnd[] = {'\r', '\n'}, kErase[] = {'\b', ' ', '\b'};
  const std::uint8_t first = data[0];
  if (first == kReturn) {
    send_line(kLineEnd);
    show_local(kLineEnd);
  } else if (first == kBackspace || first == kDelete) {
    if (!line_.empty()) {
      line_.pop_back();
      show_local(kErase);
    }
  } else if (first < kSpace || (first >= 0x80 && first < 0xa0)) {
    // A control character or a function key does not wait for the line end.
    send_line(data);
  } else {
    line_.emplace_back(data.begin(), data.end());
    show_local(data);
  }
}

/// Do a key of local editing.
/// @return False if the key has no function in local editing.
bool SessionVt::edit(Key key) {
  // The keypad types its characters.
  constexpr std::pair<Key, char32_t> kCharacters[] = {
      {Key::KeypadMinus, U'-'}, {Key::KeypadComma, U','}, {Key::KeypadPeriod, U'.'}};
  const auto found = std::ranges::find(kCharacters, key, &std::pair<Key, char32_t>::first);
  const bool digit = key >= Key::Keypad0 && key <= Key::Keypad9;
  if (screen_.editing() && (digit || found != std::end(kCharacters))) {
    do_type(digit ? U'0' + static_cast<char32_t>(key) - static_cast<char32_t>(Key::Keypad0) : found->second);
    return true;
  }
  if (!screen_.edit_key(key)) {
    return false;
  }
  screen_.scroll_to_end();
  send_replies();
  return true;
}

void SessionVt::do_key(Key key) {
  if (!connected_) {
    return;
  }
  if (key == Key::Compose) {
    compose_.start();
    return;
  }
  compose_.cancel();
  if (key == Key::Break) {
    telnet_.send_command(tn::kBreak);
  } else if (key == Key::HoldScreen) {
    toggle_hold();
  } else if (edit(key)) {
    return;
  } else if (key == Key::Answerback) {
    const Bytes text(options_.terminal.answerback.begin(), options_.terminal.answerback.end());
    trace().hide(text);
    send(text);
  } else {
    Bytes data = screen_.key(key);
    if (data.empty()) {
      data = keys().key(key);
    }
    send(data);
  }
}

void SessionVt::do_type(char32_t character) {
  if (!connected_) {
    return;
  }
  if (compose_.active()) {
    const auto result = compose_.type(character);
    if (!result) {
      return;
    }
    character = *result;
  }
  // There is no character if the sequence or the set of the host has none.
  const auto data = screen_.character(character);
  if (data && screen_.editing()) {
    screen_.scroll_to_end();
    screen_.edit_character(character);
  } else if (data) {
    // The character can be a part of a password.
    trace().hide(*data);
    send(*data);
  } else {
    alarm_ = true;
  }
}

std::size_t SessionVt::type_text(std::string_view text) {
  const auto send_text = [this](std::string_view sequence) { telnet_.send(Bytes(sequence.begin(), sequence.end())); };
  const bool marked = info().inhibit == Inhibit::None && !screen_.editing() && screen_.wants_marked_paste();
  if (marked) {
    send_text("\x1b[200~");
  }
  const std::size_t used = HostSession::type_text(text);
  if (marked) {
    send_text("\x1b[201~");
  }
  return used;
}

void SessionVt::do_mouse(const MouseEvent& event) {
  constexpr int kWheelRows = 3;
  if (const Bytes data = screen_.mouse(event); connected_ && !data.empty()) {
    telnet_.send(data);
  } else if (event.button == MouseEvent::Button::WheelUp) {
    screen_.scroll(kWheelRows);
  } else if (event.button == MouseEvent::Button::WheelDown) {
    screen_.scroll(-kWheelRows);
  }
}

}  // namespace openpcomm
