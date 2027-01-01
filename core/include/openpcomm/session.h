// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each session type. It connects a protocol, a screen and
// a keyboard.
#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "openpcomm/bidi_keyboard.h"
#include "openpcomm/bytes.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/host_pages.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"
#include "openpcomm/stream_transfer.h"
#include "openpcomm/telnet.h"
#include "openpcomm/trace.h"
#include "openpcomm/transfer.h"

namespace openpcomm {

/// How a session finds a lost connection.
struct KeepAlive {
  enum class Method : std::uint8_t { None, NoOperation, TimingMark };
  Method method = Method::None;
  std::chrono::seconds interval{60};
};

/// How text from the clipboard goes into the fields of a screen.
struct PasteRules {
  enum class Flow : std::uint8_t {
    Rows,    ///< Each line starts below the one before, and each character stays in its column.
    Fields,  ///< A tab, a new line and the end of a field continue in the next field.
  };
  Flow flow = Flow::Rows;
  /// Stop at the first character for a protected position. Else this
  /// character is lost. Only for Flow::Rows.
  bool stop_at_protected = false;
  /// Continue a line that is too long in the next row. Else its end is
  /// lost. Only for Flow::Rows.
  bool wrap = false;

  bool operator==(const PasteRules&) const = default;
};

class Session;

/// Learns about the input of the user. Input that waits for the host comes
/// when the session uses it. Pasted text does not come.
class SessionListener {
 public:
  virtual ~SessionListener() = default;
  /// Learn about a key before the session does it.
  virtual void before_key(const Session& session, Key key) = 0;
  /// Learn about a character before the session types it.
  virtual void before_type(const Session& session, char32_t character) = 0;
  /// Learn that the session did a key, a character or a mouse event.
  virtual void after_input(const Session& session) = 0;
  /// Learn that the session did a mouse event.
  /// @param old_cursor  The position of the cursor before the event.
  virtual void after_mouse(const Session& session, int old_cursor) = 0;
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
  /// operator, and at the end of the screen.
  /// @param text   The text, in UTF-8. Control characters in it have no
  ///               function, but a new line and a tab operate.
  /// @param rules  How the text goes into the fields. They have no function
  ///               on a screen without 3270 or 5250 fields.
  /// @param area   The block that gets the text. No value starts at the
  ///               cursor.
  /// @return The number of bytes of the text that the screen has now.
  std::size_t paste(std::string_view text, const PasteRules& rules = {}, const std::optional<Block>& area = {});
  /// Clear the input positions in a block.
  /// @return False if there are none, or if the keyboard is locked.
  bool erase(const Block& block);
  /// Return true if undo() has a function. Data from the host ends it.
  bool can_undo() const { return undo_.has_value(); }
  /// Write the characters again that the last paste or erase replaced.
  void undo();
  /// Move the cursor to a position.
  virtual void point(int position) = 0;
  /// Do the function of a mouse button. In most sessions, only the left
  /// button has a function: it moves the cursor.
  void mouse(const MouseEvent& event);
  /// Return true if the host gets the mouse events. Then the window does not
  /// use them to mark a block.
  virtual bool wants_mouse() const { return false; }
  /// Return the type of keyboard that the session needs.
  virtual KeyboardType keyboard() const { return KeyboardType::Keyboard3270; }
  /// Return the screen with fields that shows now, or nullptr.
  virtual const FieldScreen* fields() const { return nullptr; }
  /// Set the object that learns about the input, or nullptr. The session
  /// does not own it.
  void set_listener(SessionListener* listener) { listener_ = listener; }
  /// Use express logon for a host application. Only a 3270 session has it.
  virtual void set_express_application(const std::string& application) { static_cast<void>(application); }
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

  /// Start a file transfer. While it operates, the input of the user has no
  /// function.
  /// @param transfer  The transfer. The session owns it.
  /// @return False if the session cannot do this type of transfer now.
  bool start_transfer(std::unique_ptr<FileTransfer> transfer);
  /// Return the transfer that start_transfer() started, or nullptr.
  FileTransfer* transfer() const { return transfer_.get(); }
  /// Return true while a transfer operates.
  bool is_transferring() const { return transfer_ != nullptr && !transfer_->finished(); }
  /// Forget a transfer that is complete or has an error.
  /// @return The transfer, or nullptr if there is none.
  std::unique_ptr<FileTransfer> take_transfer();
  /// Move data of a transfer to the output, if the transfer makes it itself.
  /// The owner calls it only if the network accepts more data.
  /// @param size  The largest number of bytes.
  virtual void send_transfer_data(std::size_t size) { static_cast<void>(size); }
  /// Return the transfer that the host asks for. The screen stops until the
  /// owner calls start_transfer() or refuse_transfer().
  virtual ZmodemDetector::Request transfer_request() const { return ZmodemDetector::Request::None; }
  /// Refuse the transfer that the host asks for.
  virtual void refuse_transfer() {}

  /// Return the next print job of a printer session.
  /// @param now  The time. A job can end when no more data comes.
  /// @return No value if no job is complete.
  virtual std::optional<HostJob> take_job(Clock::time_point now) {
    static_cast<void>(now);
    return std::nullopt;
  }

  /// Return the trace of the connection.
  Trace& trace() { return trace_; }
  /// Return true if the host asked for a secure connection in Telnet, and
  /// the connection is not secure.
  bool host_wants_tls() { return telnet().tls_refused(); }

 protected:
  /// Connect a transfer to the protocol.
  /// @return False if the session cannot do this type of transfer now.
  virtual bool attach(FileTransfer& transfer) {
    static_cast<void>(transfer);
    return false;
  }
  /// Remove the transfer from the protocol.
  virtual void detach() {}
  /// Type the command that starts a transfer. Parts of it can wait for the
  /// host.
  /// @param command  The command, in ASCII.
  /// @param clear    True to press Clear first.
  void type_command(std::string_view command, bool clear);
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
  /// Do a mouse event now.
  virtual void do_mouse(const MouseEvent& event);
  /// Return true if the host works and keys must wait.
  virtual bool must_wait() const = 0;
  /// Return true to keep the keys that the user presses while the host works.
  virtual bool keeps_keys() const { return true; }
  /// Return the screen if the program can change its fields now, or nullptr.
  virtual FieldScreen* editable_screen() { return nullptr; }
  /// Move the cursor to an input position of the editable screen.
  virtual void move_to(int position) { point(position); }
  /// Show the cursor of the editable screen at a new position.
  virtual void show_cursor(int position) { static_cast<void>(position); }
  /// Change the direction of the screen.
  virtual void reverse_screen() {}
  /// Type text with the keys that a user presses.
  /// @return The number of bytes that it typed.
  virtual std::size_t type_text(std::string_view text);
  /// Return the key that goes to the next line of pasted text.
  virtual Key next_line_key() const { return Key::NewLine; }
  /// Return the character for a tab in pasted text.
  virtual char32_t pasted_tab() const { return U' '; }

 private:
  friend class BidiKeyboard;

  /// The screen before the last change by the edit functions.
  struct Undo {
    Bytes codes;
    int cursor = 0;
  };

  void use_key(Key key);
  void use_character(char32_t character);
  FieldScreen* bidi_screen();
  void do_waiting_keys();
  void check_command();
  bool type_at(int position, char32_t character);
  static int after_pasted(const FieldScreen& screen, int position);
  std::size_t paste_rows(FieldScreen& screen, std::string_view text, const PasteRules& rules, const Block& area,
                         int first_column);
  std::size_t paste_fields(FieldScreen& screen, std::string_view text);
  void keep(std::variant<Key, char32_t> item);

  static constexpr std::size_t kMaxWaitingKeys = 256;
  std::deque<std::variant<Key, char32_t>> waiting_;
  KeepAlive keep_alive_;
  Clock::time_point last_traffic_{};
  Clock::time_point last_probe_{};
  Trace trace_;
  std::optional<Undo> undo_;
  BidiKeyboard bidi_keyboard_{*this};
  SessionListener* listener_ = nullptr;
  std::unique_ptr<FileTransfer> transfer_;
};

}  // namespace openpcomm
