// SPDX-License-Identifier: AGPL-3.0-only
// A 3270 display session: TN3270E, a 3270 terminal and a text screen.
#pragma once

#include <string>
#include <vector>

#include "openpcomm/screen_text.h"
#include "openpcomm/session.h"
#include "openpcomm/terminal3270.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

/// A 3270 display session.
class Session3270 : public Session, private Tn3270Receiver {
 public:
  /// The settings of the session.
  struct Options {
    Terminal3270::Options terminal;
    std::vector<std::string> lu_names;  ///< The LU names to try, in this order.
    bool tn3270e = true;                ///< False to use only TN3270.
    Tn3270e::Functions functions = Tn3270e::default_functions();
  };

  /// @param options  The settings.
  explicit Session3270(Options options);

  void point(int position) override;
  const Screen& screen() const override;
  OperatorInfo info() const override;
  bool take_alarm() override { return terminal_.take_alarm(); }

  /// Return the terminal, for tests and for the programming interfaces.
  Terminal3270& terminal() { return terminal_; }
  /// Show the terminal, also if the host sent no 3270 data. Use it only for
  /// tests and measurements.
  void show_terminal() { text_shown_ = false; }
  /// Return the protocol object.
  const Tn3270e& protocol() const { return telnet_; }

  /// Return the terminal type for a screen size.
  /// @param size      The alternate size.
  /// @param extended  True for a terminal with color and highlighting.
  static std::string terminal_type(ScreenSize size, bool extended);

 private:
  Telnet& telnet() override { return telnet_; }
  void on_connected() override;
  void on_disconnected() override;
  void do_key(Key key) override;
  void do_type(char32_t character) override;
  bool must_wait() const override;

  CommandResult on_3270(ByteView record) override;
  void on_sscp(ByteView text) override;
  void on_nvt(ByteView text) override;
  void on_mode_changed() override;
  void on_bind(const BindImage& bind) override;
  void on_unbind() override;
  void on_send_permission(bool permitted) override { send_permitted_ = permitted; }
  bool on_bid() override;

  void send_records();
  void text_key(Key key);
  void send_text(const std::string& text);
  bool text_mode() const { return telnet_.mode() == Tn3270e::Mode::Nvt; }

  Options options_;
  Terminal3270 terminal_;
  Tn3270e telnet_;
  ScreenText text_;
  bool connected_ = false;
  bool text_shown_ = true;  ///< True while the text screen is on the display.
  bool send_permitted_ = true;
};

}  // namespace openpcomm
