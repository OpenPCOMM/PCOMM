// SPDX-License-Identifier: AGPL-3.0-only
// The part that is the same for 3270 and 5250 sessions: a text screen until
// the host sends its first data stream.
#pragma once

#include <string>

#include "openpcomm/screen_text.h"
#include "openpcomm/host_session.h"

namespace openpcomm {

/// A session that shows a text screen or the screen of a terminal.
class TextSession : public HostSession {
 public:
  const Screen& screen() const final;
  OperatorInfo info() const override;

  /// Show the terminal, also if the host sent no data for it. Use it only
  /// for tests and measurements.
  void show_terminal() { text_shown_ = false; }

 protected:
  TextSession() : text_(24, 80) {}

  /// Return the screen of the terminal.
  virtual const Screen& terminal_screen() const = 0;
  /// Return true if the connection sends only text.
  virtual bool text_mode() const = 0;
  /// Send text to the host.
  virtual void send_text(ByteView text) = 0;

  void on_connected() override;
  void on_disconnected() override { connected_ = false; }
  Key next_line_key() const override { return text_mode() ? Key::Enter : Key::NewLine; }
  bool is_connected() const { return connected_; }
  bool text_shown() const { return text_shown_; }
  /// Show text from the host.
  void show_text(ByteView text);
  /// Do a key on the text screen.
  void text_key(Key key);
  /// Type a character on the text screen.
  void text_type(char32_t character);

 private:
  void send_and_show(const std::string& text);

  ScreenText text_;
  bool connected_ = false;
  bool text_shown_ = true;
};

}  // namespace openpcomm
