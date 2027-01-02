// SPDX-License-Identifier: AGPL-3.0-only
// The interface of each session type. A window, a macro and a program use a
// session only through it.
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "openpcomm/auxiliary_devices.h"
#include "openpcomm/bytes.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/host_pages.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"
#include "openpcomm/stream_transfer.h"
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
/// screen. No function waits. HostSession has the work that is the same for all
/// sessions of this library.
class Session {
 public:
  using Clock = std::chrono::steady_clock;

  virtual ~Session() = default;
  Session() = default;
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  /// Start the protocol after the connection opens.
  /// @param now  The time.
  virtual void connected(Clock::time_point now) = 0;
  /// Learn that the connection ended. The screen stays.
  virtual void disconnected() = 0;
  /// Use bytes from the host.
  virtual void receive(ByteView data, Clock::time_point now) = 0;
  /// Return the bytes to send to the host.
  virtual Bytes take_output() = 0;
  /// Send a keep-alive command if it is time for one.
  /// @return False if the host did not answer the last one. Then the owner
  ///         closes the connection.
  virtual bool tick(Clock::time_point now) = 0;
  /// Set the keep-alive method.
  virtual void set_keep_alive(KeepAlive settings) = 0;

  /// Do a key. If the host works on a request, the key waits for it.
  virtual void key(Key key) = 0;
  /// Type a character. It also waits while the host works.
  virtual void type(char32_t character) = 0;
  /// Type text from the clipboard. It stops at the first error of the
  /// operator, and at the end of the screen.
  /// @param text   The text, in UTF-8. Control characters in it have no
  ///               function, but a new line and a tab operate.
  /// @param rules  How the text goes into the fields. They have no function
  ///               on a screen without 3270 or 5250 fields.
  /// @param area   The block that gets the text. No value starts at the
  ///               cursor.
  /// @return The number of bytes of the text that the screen has now.
  virtual std::size_t paste(std::string_view text, const PasteRules& rules = {},
                            const std::optional<Block>& area = {}) = 0;
  /// Clear the input positions in a block.
  /// @return False if there are none, or if the keyboard is locked.
  virtual bool erase(const Block& block) = 0;
  /// Return true if undo() has a function. Data from the host ends it.
  virtual bool can_undo() const = 0;
  /// Write the characters again that the last paste or erase replaced.
  virtual void undo() = 0;
  /// Move the cursor to a position.
  virtual void point(int position) = 0;
  /// Do the function of a mouse button. In most sessions, only the left
  /// button has a function: it moves the cursor.
  virtual void mouse(const MouseEvent& event) = 0;
  /// Return true if the host gets the mouse events. Then the window does not
  /// use them to mark a block.
  virtual bool wants_mouse() const { return false; }
  /// Return the type of keyboard that the session needs.
  virtual KeyboardType keyboard() const { return KeyboardType::Keyboard3270; }
  /// Return the screen with fields that shows now, or nullptr.
  virtual const FieldScreen* fields() const { return nullptr; }
  /// Return the programs that exchange structured fields with the host.
  /// @return A null pointer if the session cannot have them.
  virtual FieldPrograms* field_programs() { return nullptr; }
  /// Send the structured fields of a program to the host. Only a session with
  /// field_programs() does it.
  /// @param id  The ID of the program.
  virtual void send_fields(int id, ByteView fields) { static_cast<void>(id), static_cast<void>(fields); }
  /// Set the object that learns about the input, or nullptr. The session
  /// does not own it.
  virtual void set_listener(SessionListener* listener) = 0;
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
  virtual bool start_transfer(std::unique_ptr<FileTransfer> transfer) {
    static_cast<void>(transfer);
    return false;
  }
  /// Return the transfer that start_transfer() started, or nullptr.
  virtual FileTransfer* transfer() const { return nullptr; }
  /// Return true while a transfer operates.
  bool is_transferring() const { return transfer() != nullptr && !transfer()->finished(); }
  /// Forget a transfer that is complete or has an error.
  /// @return The transfer, or nullptr if there is none.
  virtual std::unique_ptr<FileTransfer> take_transfer() { return nullptr; }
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
  virtual Trace& trace() = 0;
  /// Return true if the host asked for a secure connection in Telnet, and
  /// the connection is not secure.
  virtual bool host_wants_tls() = 0;
};

}  // namespace openpcomm
