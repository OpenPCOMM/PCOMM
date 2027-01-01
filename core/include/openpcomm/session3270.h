// SPDX-License-Identifier: AGPL-3.0-only
// A 3270 display session: TN3270E, a 3270 terminal and a text screen.
#pragma once

#include <string>
#include <vector>

#include "openpcomm/terminal3270.h"
#include "openpcomm/text_session.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

/// A 3270 display session.
class Session3270 : public TextSession, private Tn3270Receiver {
 public:
  /// The settings of the session.
  struct Options {
    Terminal3270::Options terminal;
    std::vector<std::string> lu_names;  ///< The LU names to try, in this order.
    bool tn3270e = true;                ///< False to use only TN3270.
    /// The name of the host application for express logon, or an empty text
    /// if the session does not use express logon.
    std::string express_application = {};
    Tn3270e::Functions functions = Tn3270e::default_functions();
  };

  /// @param options  The settings.
  explicit Session3270(Options options);

  void point(int position) override;
  OperatorInfo info() const override;
  const FieldScreen* fields() const override;
  bool take_alarm() override { return terminal_.take_alarm(); }

  /// Use express logon for a host application. The host must know the
  /// certificate of the user. It then replaces the texts )USR.ID( and
  /// )PSS.WD( on a logon screen with a user name and a password for one use.
  /// @param application  The name of the application, or an empty text.
  void set_express_application(const std::string& application) override { telnet_.set_express_application(application); }

  /// Return the terminal, for tests and for the programming interfaces.
  Terminal3270& terminal() { return terminal_; }
  /// Send the structured fields of a device to the host.
  /// @param id  The ID of the device. Refer to AuxiliaryDevices.
  void send_fields(int id, ByteView fields) {
    terminal_.send_fields(id, fields);
    send_records();
  }
  /// Return the protocol object.
  const Tn3270e& protocol() const { return telnet_; }

  /// Return the terminal type for a screen size.
  /// @param size      The alternate size.
  /// @param extended  True for a terminal with color and highlighting.
  static std::string terminal_type(ScreenSize size, bool extended);

 private:
  Telnet& telnet() override { return telnet_; }
  const Screen& terminal_screen() const override { return terminal_; }
  bool text_mode() const override { return telnet_.mode() == Tn3270e::Mode::Nvt; }
  void send_text(ByteView text) override { telnet_.send_text(text); }
  void on_connected() override;
  void on_disconnected() override;
  void do_key(Key key) override;
  void do_type(char32_t character) override;
  bool must_wait() const override;
  FieldScreen* editable_screen() override;
  void show_cursor(int position) override { terminal_.set_cursor(position); }
  void reverse_screen() override { terminal_.set_right_to_left(!terminal_.right_to_left()); }
  bool attach(FileTransfer& transfer) override;
  void detach() override { terminal_.set_transfer(nullptr); }

  CommandResult on_3270(ByteView record) override;
  void on_sscp(ByteView text) override;
  void on_nvt(ByteView text) override { show_text(text); }
  void on_mode_changed() override;
  void on_bind(const BindImage& bind) override;
  void on_unbind() override;
  void on_send_permission(bool permitted) override { send_permitted_ = permitted; }
  bool on_bid() override;

  void send_records();

  Options options_;
  Terminal3270 terminal_;
  Tn3270e telnet_;
  bool send_permitted_ = true;
};

}  // namespace openpcomm
