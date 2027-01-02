// SPDX-License-Identifier: AGPL-3.0-only
// A session with a VT host: Telnet, a VT screen and a VT keyboard.
#pragma once

#include <string>
#include <vector>

#include "openpcomm/screen_vt.h"
#include "openpcomm/host_session.h"
#include "openpcomm/telnet_vt.h"

namespace openpcomm {

/// A VT display session.
class SessionVt : public HostSession {
 public:
  /// The settings of the session.
  struct Options {
    ScreenVt::Options terminal;
    bool backspace_is_delete = true;  ///< False if Backspace sends BS.
    bool host_printing = true;        ///< False ignores the text that the host prints.
    bool find_transfers = false;      ///< Examine the text for the start of a ZMODEM transfer.

    bool operator==(const Options&) const = default;
  };

  /// @param options  The settings.
  explicit SessionVt(Options options);

  /// The user cannot move the cursor of a VT terminal with the mouse.
  void point(int) override {}
  /// Send the mouse event, if the host asked for it. Else the wheel moves
  /// the view to older or newer rows.
  bool wants_mouse() const override { return connected_ && screen_.wants_mouse(); }
  KeyboardType keyboard() const override { return KeyboardType::KeyboardVt; }
  const Screen& screen() const override { return screen_; }
  OperatorInfo info() const override;
  bool take_alarm() override;
  void scroll(int rows) override { screen_.scroll(rows); }
  int history() const override { return screen_.history(); }
  std::string title() const override { return screen_.title(); }
  std::string take_printed() override;
  void send_transfer_data(std::size_t size) override;
  ZmodemDetector::Request transfer_request() const override { return detector_.request(); }
  void refuse_transfer() override;

  /// Return the terminal.
  const ScreenVt& terminal() const { return screen_; }

 private:
  Telnet& telnet() override { return telnet_; }
  void on_connected() override;
  void on_disconnected() override;
  void do_key(Key key) override;
  void do_type(char32_t character) override;
  void do_mouse(const MouseEvent& event) override;
  bool must_wait() const override { return false; }
  Key next_line_key() const override { return Key::Enter; }
  /// Type text from the clipboard. If the host asked for it, control
  /// sequences show the start and the end of the text.
  std::size_t type_text(std::string_view text) override;
  char32_t pasted_tab() const override { return U'\t'; }

  /// Connect a transfer to the line. Its command goes out now.
  bool attach(FileTransfer& transfer) override;
  /// Show the text that came after the end of the transfer.
  void detach() override;

  void on_text(ByteView text);
  void show_or_hold(ByteView text);
  void show(ByteView text);
  void send(ByteView data);
  void show_local(ByteView data);
  void edit_line(ByteView data);
  void send_line(ByteView end);
  void send_replies();
  bool edit(Key key);
  void toggle_hold();
  VtKeyboard keys() const;

  Options options_;
  ScreenVt screen_;
  TelnetVt telnet_;
  VtCompose compose_;
  ZmodemDetector detector_;
  StreamTransfer* stream_ = nullptr;  ///< The transfer that uses the line.
  bool connected_ = false;
  bool alarm_ = false;
  bool held_ = false;  ///< Hold Screen is on.
  Bytes held_text_;    ///< The text that came while Hold Screen was on.
  std::vector<Bytes> line_;  ///< The characters of the line that the host does not have yet.
};

}  // namespace openpcomm
