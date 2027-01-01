// SPDX-License-Identifier: AGPL-3.0-only
// The data that the programming interfaces and the emulator give to each
// other.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/archive.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/profile.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// The result of a request to the emulator.
enum class ApiResult : std::uint8_t {
  Ok,
  NoEmulator,     ///< The emulator does not operate.
  NoSession,      ///< There is no session with this letter.
  NotOpen,        ///< The program did not open the session.
  Busy,           ///< The host works, or a file transfer operates.
  Locked,         ///< The keyboard is locked for a different cause.
  BadPosition,    ///< The position is not on the screen.
  BadParameter,
  InUse,          ///< A different program has the session.
  Queued,         ///< A different program has the lock. Try again.
  NoWatch,        ///< The program did not start this watch.
  Empty,          ///< There is no event.
  Closed,         ///< The session stopped.
  NotSupported,   ///< This type of session does not have the function.
  NotFound,       ///< There is no such file.
  Failed,
};

/// What the emulator does for a program.
enum class ApiOperation : std::uint8_t {
  List,           ///< Return the sessions: a list of ApiSession.
  Describe,       ///< Return one ApiSession.
  Look,           ///< Return an ApiView.
  Open,           ///< Use a session. Numbers: the ApiSharing. Text: the key for shared use.
  Close,          ///< Stop to use a session.
  Press,          ///< Do keys. Data: a list of key codes. Returns the number of keys done.
  Write,          ///< Write text into fields. Numbers: the position. Returns the characters written.
  Point,          ///< Move the cursor. Numbers: the position.
  Hold,           ///< Lock the keyboard for the user. Numbers: 1 to start, 0 to stop.
  Watch,          ///< Start a watch. Numbers: the ApiWatch and the options. Data: an ApiNotice.
  Unwatch,        ///< Stop a watch. Numbers: the ApiWatch.
  Events,         ///< Return the events of a watch. Numbers: the ApiWatch, 1 to keep the events.
  NextKey,        ///< Return the next key of the user. Numbers: 1 for the next click, as an ApiClick code.
  Beep,           ///< Make a sound.
  Lock,           ///< Lock a function for other programs. Numbers: the ApiLock, 1 or 0, 1 to wait in a queue.
  Transfer,       ///< Start a file transfer. Numbers: 1 to send, the longest wait in seconds. Text: the command.
  Progress,       ///< Return the state of the file transfer: an ApiProgress.
  CancelTransfer,
  Play,           ///< Start a macro. Text: its name. Numbers: 1 if the text is the macro itself.
  Connect,        ///< Connect to the host or disconnect. Numbers: 1 or 0.
  LimitIdle,      ///< Limit the time without an application of the host. Numbers: the minutes, or 0.
  Start,          ///< Start a session. Text: the profile. Numbers: the ApiShow. Returns the letter.
  Stop,           ///< Stop a session. Numbers: the ApiSave.
  GetWindow,      ///< Return an ApiWindow.
  SetWindow,      ///< Change the window. Data: an ApiWindow.
  Rename,         ///< Set a name. Numbers: the ApiName. Text: the name, or an empty text for the usual one.
  OpenFields,     ///< Use structured fields. Data: a query reply. Returns the ID of the device and the reply with it.
  CloseFields,    ///< Stop to use structured fields. Numbers: the ID. Returns the number of reads that did not end.
  SendFields,     ///< Send structured fields to the host. Numbers: the ID. Data: the fields.
  ReadFields,     ///< Wait for structured fields. Numbers: the ID, the number of this read. Data: an ApiNotice.
  TakeFields,     ///< Return structured fields. Numbers: the ID, the number of the read or 0, the largest size.
  Print,          ///< Print the screen.
  Leave,          ///< Stop each use by this program.
};

/// How a program shares a session with other programs.
enum class ApiSharing : std::uint8_t { SuperWrite, WriteSuper, WriteWrite, WriteRead, WriteNone, ReadWrite };

/// Return true if two programs can use one session at the same time.
bool can_share(ApiSharing one, ApiSharing other);

/// What a program can learn about.
enum class ApiWatch : std::uint8_t {
  Update,         ///< Changes of the screen and of the information area.
  Closing,        ///< The user or a program closes the session.
  Keys,           ///< The keys of the user, which do not go to the session.
  Communication,  ///< The connection to the host.
  Clicks,         ///< The clicks of the user, which do not go to the session. The options are ApiClick values.
};
inline constexpr int kApiWatchCount = 5;

/// The clicks that a watch can have, and a click as a code: the position in
/// the low 16 bits, and two of these bits.
enum ApiClick : int {
  kLeftClick = 0x10000,
  kRightClick = 0x20000,
  kMiddleClick = 0x40000,
  kSingleClick = 0x80000,
  kDoubleClick = 0x100000,
};

/// The changes of a session. A watch can have some of them.
enum ApiChange : int {
  kScreenChange = 1,
  kAreaChange = 2,
  kAlarm = 4,
  kPrintEnd = 8,
  kScreenByHost = 16,   ///< Only changes of the screen from the host.
  kConnected = 32,
  kDisconnected = 64,
  kSessionClosed = 128,
  kCloseRequest = 256,  ///< The user wants to close the session.
};

/// Return the number that EHLLAPI has for the events of a watch.
/// @param events  The ApiChange values.
int api_event_code(ApiWatch watch, int events);

/// The functions that a program can lock for other programs.
enum class ApiLock : std::uint8_t { Screen, Window };

/// How the window of a new session shows.
enum class ApiShow : std::uint8_t { Normal, Hidden, Minimized, Maximized };

/// What the emulator does with the profile of a session that stops.
enum class ApiSave : std::uint8_t { AsProfile, Save, DoNotSave };

/// The names that a program can change.
enum class ApiName : std::uint8_t { Window, TaskList };

/// How the emulator tells a program about an event. The program can also ask
/// with ApiOperation::Events.
struct ApiNotice {
  /// The ways to tell it.
  enum class Kind : std::uint8_t { None, Message, Event };
  Kind kind = Kind::None;
  std::uint64_t window = 0;     ///< The window that gets the message.
  std::uint32_t message = 0;
  std::uint64_t parameter = 0;  ///< The first parameter of the message.
  std::uint16_t function = 0;   ///< The low word of the second parameter. The high word is the code.
  std::string event = {};       ///< The name of an event object.

  /// Save or restore the values.
  void archive(Archive& archive);
};

/// One session, without its screen.
struct ApiSession {
  char letter = 0;
  std::string name = {};      ///< The name of the profile, without the folder and the extension.
  std::string profile = {};   ///< The path of the profile.
  SessionType type = SessionType::Display3270;
  int rows = 24, columns = 80;
  int code_page = 37;
  bool connected = false;   ///< There is a connection to the host.
  bool wanted = false;      ///< The session connects or has a connection.
  bool color = true;
  bool playing = false;     ///< A macro or a script plays.
  bool macro_failed = false;  ///< The last macro stopped with an error.
  std::uint8_t key_locks = 0;  ///< The states of the keyboard: 1 for Caps Lock, 2 for Num Lock and 4 for Shift.
  bool permitted = true;    ///< The user permits programs to use the screen and the keyboard.
  std::string host = {};
  int port = 23;
  std::string lu_name = {};
  bool secure = false;
  std::uint64_t window = 0;  ///< The handle of the window.
  std::uint32_t process = 0;

  void archive(Archive& archive);
};

/// One position of a screen for a program.
struct ApiCell {
  /// The bits of `look`.
  enum : std::uint8_t {
    kIsAttribute = 1, kHidden = 2, kUnderline = 4, kBlink = 8, kReverse = 16, kSeparator = 32, kBright = 64, kWide = 128,
  };
  char32_t character = 0;       ///< 0 for an empty position and for an attribute.
  std::uint8_t attribute = 0;   ///< The code of the field attribute, if there is one here.
  std::uint8_t look = 0;
  std::uint8_t foreground = 0;  ///< A value of Color from 0 to 15.
  std::uint8_t background = 0;
  bool has_color = false;       ///< The host selected the color.

  bool is(std::uint8_t bit) const { return (look & bit) != 0; }
  bool operator==(const ApiCell&) const = default;
};

/// One field of a screen.
struct ApiField {
  int start = 0;  ///< The first position after the attribute.
  int length = 0;
  std::uint8_t attribute = 0;  ///< The bits of the data stream.
  bool is_protected = false;
  bool numeric = false;
  bool hidden = false;
  bool bright = false;
  bool modified = false;
  bool pen = false;  ///< A light pen can select the field.

  void archive(Archive& archive);
};

/// The screen of a session at one time.
struct ApiView {
  ApiSession session;
  KeyboardType keyboard = KeyboardType::Keyboard3270;
  OperatorInfo info;
  int cursor = 0;
  bool transferring = false;
  bool held = false;  ///< A program locked the keyboard for the user.
  Block mark = {0, 0, 0, 0};  ///< The block that the user marked. Without one, it has no rows.
  std::vector<ApiCell> cells;
  std::vector<ApiField> fields;  ///< In the order of the screen. Empty if the screen has no fields.

  int rows() const { return session.rows; }
  int columns() const { return session.columns; }
  int size() const { return static_cast<int>(cells.size()); }
  /// Return the field that has a position. The position of an attribute
  /// gives the field after it.
  /// @return The index in the list, or -1.
  int field_at(int position) const;

  void archive(Archive& archive);
};

/// The state of the window of a session.
struct ApiWindow {
  /// The bits of `flags`. To change the window, a program sets the bits of
  /// the values that it wants to change.
  enum : int {
    kSize = 0x0001, kMove = 0x0002, kOrder = 0x0004, kVisible = 0x0008, kInvisible = 0x0010, kActive = 0x0080,
    kInactive = 0x0100, kMinimized = 0x0400, kMaximized = 0x0800, kRestored = 0x1000,
  };
  /// The special values of `behind`.
  static constexpr std::uint64_t kFront = 3, kBack = 4;

  int flags = 0;
  int x = 0, y = 0, width = 0, height = 0;  ///< In pixels from the upper left corner of the display.
  std::uint64_t behind = 0;                 ///< The window that is before this one.
  std::uint64_t window = 0;
  std::string title = {};
  int font_width = 0, font_height = 0;
  int first_row = 1, first_column = 1;      ///< The first position that shows, from 1.
  int screen_x = 0, screen_y = 0, screen_width = 0, screen_height = 0;  ///< The rectangle of the characters.

  void archive(Archive& archive);
};

/// The state of a file transfer.
struct ApiProgress {
  enum class State : std::uint8_t { None, Running, Complete, NoFile, Cancelled, Failed };
  State state = State::None;
  std::uint64_t bytes = 0;
  std::string message = {};  ///< The text of the host or the cause of an error.

  void archive(Archive& archive);
};

/// The codes of ApiOperation::Press and of the intercepted keys. A code is a
/// character, or a Key with kApiKey, or a function of the program with
/// kApiCommand.
inline constexpr std::uint32_t kApiKey = 0x80000000, kApiCommand = 0x40000000;
constexpr std::uint32_t api_key(Key key) { return kApiKey | static_cast<std::uint32_t>(key); }
/// The functions of the program that a key code can have.
enum class ApiCommand : std::uint8_t {
  PrintScreen,
  Jump,        ///< Select the window of the session.
  ResetError,  ///< Unlock the keyboard after an error of the operator, and do nothing if there is none.
};
constexpr std::uint32_t api_command(ApiCommand command) { return kApiCommand | static_cast<std::uint32_t>(command); }

/// A request of a program.
struct ApiRequest {
  ApiOperation operation = ApiOperation::List;
  /// The program: the number of its process, and a part of the program if
  /// its parts use sessions independently.
  std::uint64_t client = 0;
  char session = 0;
  int numbers[3] = {};
  std::string text = {};
  Bytes data = {};

  void archive(Archive& archive);
};

/// The answer to a request.
struct ApiReply {
  ApiResult result = ApiResult::Ok;
  int number = 0;
  std::string text = {};
  Bytes data = {};

  void archive(Archive& archive);
};

/// Return an object as bytes.
template <typename T>
Bytes to_bytes(T item) {
  Archive archive;
  item.archive(archive);
  return archive.take();
}

/// Make an object from bytes.
/// @return No value if the bytes are not correct.
template <typename T>
std::optional<T> from_bytes(ByteView data) {
  Archive archive(data);
  T out;
  out.archive(archive);
  return archive.ok() ? std::optional(std::move(out)) : std::nullopt;
}

}  // namespace openpcomm
