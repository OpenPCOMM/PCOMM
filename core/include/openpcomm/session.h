// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each session type. It connects a protocol, a screen and
// a keyboard.
#pragma once

#include <chrono>
#include <deque>
#include <string>
#include <string_view>
#include <variant>

#include "openpcomm/bytes.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"
#include "openpcomm/telnet.h"
#include "openpcomm/trace.h"

namespace openpcomm {

/// How a session finds a lost connection.
struct KeepAlive {
  enum class Method : std::uint8_t { None, NoOperation, TimingMark };
  Method method = Method::None;
  std::chrono::seconds interval{60};
};

/// A terminal session without the connection and without the window. The
/// owner gives it the bytes from the host, sends the output, and paints the
/// screen. No function waits.
class Session {
 public:
  using Clock = std::chrono::steady_clock;

  virtual ~Session() = default;
  Session() = default;
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  /// Start the protocol after the connection opens.
  /// @param now  The time.
  void connected(Clock::time_point now);
  /// Learn that the connection ended. The screen stays.
  void disconnected();
  /// Use bytes from the host.
  void receive(ByteView data, Clock::time_point now);
  /// Return the bytes to send to the host.
  Bytes take_output();
  /// Send a keep-alive command if it is time for one.
  /// @return False if the host did not answer the last one. Then the owner
  ///         closes the connection.
  bool tick(Clock::time_point now);
  /// Set the keep-alive method.
  void set_keep_alive(KeepAlive settings) { keep_alive_ = settings; }

  /// Do a key. If the host works on a request, the key waits for it.
  void key(Key key);
  /// Type a character. It also waits while the host works.
  void type(char32_t character);
  /// Type text from the clipboard. It stops at the first error of the
  /// operator, for example at a protected field.
  /// @param text  The text, in UTF-8. Control characters in it have no
  ///              function, but a new line and a tab operate.
  virtual void paste(std::string_view text);
  /// Move the cursor to a position.
  virtual void point(int position) = 0;
  /// Do the function of a mouse button. In most sessions, only the left
  /// button has a function: it moves the cursor.
  virtual void mouse(const MouseEvent& event);
  /// Return the type of keyboard that the session needs.
  virtual KeyboardType keyboard() const { return KeyboardType::Keyboard3270; }
  /// Use a password when the next connection starts. Only some sessions
  /// have an automatic sign-on.
  virtual void set_password(const std::string& password) { static_cast<void>(password); }

  /// Return the screen to paint. The object can change after each event.
  virtual const Screen& screen() const = 0;
  /// Return the information for the operator information area.
  virtual OperatorInfo info() const = 0;
  /// Return true one time after the host sounds the alarm.
  virtual bool take_alarm() { return false; }

  /// Move the view to older or newer rows. Only some sessions keep the rows
  /// that left the screen.
  /// @param rows  The number of rows. A positive number shows older rows.
  virtual void scroll(int rows) { static_cast<void>(rows); }
  /// Return the number of old rows that the session keeps now.
  virtual int history() const { return 0; }
  /// Return the title that the host gave the window, or an empty text.
  virtual std::string title() const { return {}; }
  /// Return the text that the host sent to the printer, and forget it.
  virtual std::string take_printed() { return {}; }

  /// Return the trace of the connection.
  Trace& trace() { return trace_; }
  /// Return true if the host asked for a secure connection in Telnet, and
  /// the connection is not secure.
  bool host_wants_tls() { return telnet().tls_refused(); }

 protected:
  /// Return the protocol object of the derived class.
  virtual Telnet& telnet() = 0;
  /// Start the protocol with an empty state.
  virtual void on_connected() = 0;
  /// Lock the keyboard after the connection ended.
  virtual void on_disconnected() = 0;
  /// Hide the text of password fields in the trace of the next output.
  /// @param screen  The screen that the output is from.
  void hide_passwords(const FieldScreen& screen);
  /// Do a key now.
  virtual void do_key(Key key) = 0;
  /// Type a character now.
  virtual void do_type(char32_t character) = 0;
  /// Return true if the host works and keys must wait.
  virtual bool must_wait() const = 0;
  /// Return true to keep the keys that the user presses while the host works.
  virtual bool keeps_keys() const { return true; }
  /// Return the key that goes to the next line of pasted text.
  virtual Key next_line_key() const { return Key::NewLine; }
  /// Return the character for a tab in pasted text.
  virtual char32_t pasted_tab() const { return U' '; }

 private:
  void do_waiting_keys();
  void keep(std::variant<Key, char32_t> item);

  static constexpr std::size_t kMaxWaitingKeys = 256;
  std::deque<std::variant<Key, char32_t>> waiting_;
  KeepAlive keep_alive_;
  Clock::time_point last_traffic_{};
  Clock::time_point last_probe_{};
  Trace trace_;
};

}  // namespace openpcomm
