// SPDX-License-Identifier: AGPL-3.0-only
// A 5250 display session: TN5250E, a 5250 terminal and a text screen.
#pragma once

#include <string>

#include "openpcomm/terminal5250.h"
#include "openpcomm/text_session.h"
#include "openpcomm/tn5250e.h"

namespace openpcomm {

/// A 5250 display session.
class Session5250 : public TextSession, private Tn5250Receiver {
 public:
  /// The settings of the session.
  struct Options {
    Terminal5250::Options terminal;
    /// The settings of the connection. The session sets the terminal type
    /// and the code page from the terminal.
    Tn5250e::Options connection;
  };

  /// @param options  The settings.
  explicit Session5250(Options options);

  void point(int position) override { do_mouse({.position = position}); }
  const FieldScreen* fields() const override;
  KeyboardType keyboard() const override { return KeyboardType::Keyboard5250; }
  void set_password(const std::string& password) override { telnet_.set_password(password); }
  OperatorInfo info() const override;
  bool take_alarm() override { return terminal_.take_alarm(); }

  /// Return the terminal, for tests and for the programming interfaces.
  Terminal5250& terminal() { return terminal_; }
  /// Return the protocol object.
  const Tn5250e& protocol() const { return telnet_; }

 private:
  Telnet& telnet() override { return telnet_; }
  const Screen& terminal_screen() const override { return terminal_.screen(); }
  bool text_mode() const override { return !telnet_.in_records(); }
  void send_text(ByteView text) override { telnet_.send_text(text); }
  void on_connected() override;
  void do_key(Key key) override;
  void do_type(char32_t character) override;
  void do_mouse(const MouseEvent& event) override;
  bool must_wait() const override { return !text_mode() && terminal_.is_busy(); }
  FieldScreen* editable_screen() override;
  void reverse_screen() override { terminal_.screen().set_right_to_left(!terminal_.screen().right_to_left()); }
  void move_to(int position) override { terminal_.move_to(position); }
  bool keeps_keys() const override { return terminal_.keeps_keys(); }

  void on_5250(const Record5250& record) override;
  void on_text(ByteView text) override { show_text(text); }
  void on_startup(const StartupResponse& response) override;

  void send_records();

  Terminal5250 terminal_;
  Tn5250e telnet_;
};

}  // namespace openpcomm
