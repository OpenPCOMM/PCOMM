// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/text_session.h"

namespace openpcomm {

const Screen& TextSession::screen() const {
  if (text_shown_) {
    return text_;
  }
  return terminal_screen();
}

OperatorInfo TextSession::info() const {
  OperatorInfo out;
  const Screen& shown = screen();
  out.row = shown.cursor() / shown.columns() + 1;
  out.column = shown.cursor() % shown.columns() + 1;
  return out;
}

void TextSession::on_connected() {
  text_.clear();
  connected_ = text_shown_ = true;
}

void TextSession::show_text(ByteView text) {
  if (!text_shown_) {
    text_.clear();
    text_shown_ = true;
  }
  text_.write(text);
}

void TextSession::text_key(Key key) {
  switch (key) {
    case Key::Enter: send_and_show("\r\n"); break;
    case Key::Backspace: send_and_show("\b"); break;
    case Key::Tab: send_and_show("\t"); break;
    default: break;
  }
}

void TextSession::text_type(char32_t character) {
  if (character < 0x100) {
    // The character can be a part of a password.
    const auto byte = static_cast<std::uint8_t>(character);
    trace().hide({&byte, 1});
    send_and_show(std::string(1, static_cast<char>(character)));
  }
}

/// Send text, and show it if the host does not.
void TextSession::send_and_show(const std::string& text) {
  const ByteView bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
  send_text(bytes);
  if (!telnet().remote_enabled(option::kEcho)) {
    text_.write(bytes);
  }
}

}  // namespace openpcomm
