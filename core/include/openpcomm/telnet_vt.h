// SPDX-License-Identifier: AGPL-3.0-only
// Telnet for hosts that send characters: Linux, UNIX and OpenVMS.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "openpcomm/screen.h"
#include "openpcomm/telnet.h"

namespace openpcomm {

/// The client side of Telnet for a VT terminal. It gives the host the
/// terminal type (RFC 1091) and the size of the window (RFC 1073).
class TelnetVt : public Telnet {
 public:
  /// The settings of the connection.
  struct Options {
    /// The names for the host, the best one first. The list must not be empty.
    std::vector<std::string> terminal_types = {"VT220"};
    ScreenSize size;
  };
  /// Uses the bytes from the host.
  using Receiver = std::function<void(ByteView)>;

  /// @param options   The settings.
  /// @param receiver  The function that gets the bytes for the terminal.
  TelnetVt(Options options, Receiver receiver);

  void reset() override;
  /// Send the bytes of a key or an answer of the terminal.
  /// @param text  The bytes. If the host does not use the binary mode, a
  ///              carriage return gets a NUL after it (RFC 854).
  void send(ByteView text);
  /// Send the bytes of a file. If the host does not use the binary mode,
  /// each carriage return gets a NUL. A host can change CR LF to one byte.
  void send_file_data(ByteView data) { send_with_nul(data, true); }
  /// Learn that the size of the screen changed.
  void resize(ScreenSize size);
  /// Return true if this side must show the characters that the user types.
  bool local_echo() const { return !remote_enabled(option::kEcho); }
  /// Return true if the host reads complete lines. Such a host has no echo
  /// and no Suppress Go Ahead (RFC 857 and 858).
  bool line_mode() const { return local_echo() && !remote_enabled(option::kSuppressGoAhead); }

 private:
  bool accept_local(std::uint8_t opt) const override;
  bool accept_remote(std::uint8_t opt) const override;
  void on_data(ByteView data) override;
  void on_option_changed(std::uint8_t opt) override;
  std::string next_terminal_type() override;
  void send_size();
  void send_with_nul(ByteView text, bool before_line_feed);

  Options options_;
  Receiver receiver_;
  std::size_t next_type_ = 0;
  bool after_return_ = false;  ///< True if the last byte from the host was a carriage return.
};

}  // namespace openpcomm
