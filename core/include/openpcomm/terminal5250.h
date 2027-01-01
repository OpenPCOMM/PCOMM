// SPDX-License-Identifier: AGPL-3.0-only
// A 5250 display terminal: commands, keys and operator errors.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "openpcomm/keyboard.h"
#include "openpcomm/screen5250.h"
#include "openpcomm/tn5250e.h"

namespace openpcomm {

class Reader5250;

/// A type of 5250 display.
struct Model5250 {
  std::string_view name;  ///< The machine type and the model, for example 3477-FC.
  bool color = true;
  bool wide = false;      ///< True if the display also has 27 rows and 132 columns.
  bool enhanced = true;   ///< True if the host can use windows and controls.

  /// Return the terminal type for Telnet.
  std::string terminal_type() const { return "IBM-" + std::string(name); }
  /// Return all types.
  static std::span<const Model5250> all();
  /// Find a type from its name.
  /// @return nullptr if the name is not known.
  static const Model5250* find(std::string_view name);
};

/// A function that the host connects to a mouse event.
struct MouseButton5250 {
  std::uint8_t flags = 0;
  std::uint8_t first = 0;   ///< The number of the event.
  std::uint8_t second = 0;  ///< The number of the last event, if there are two.
  std::uint8_t aid = 0;     ///< The code for the host.

  bool two_events() const { return flags & 0x80; }
  bool moves_cursor() const { return flags & 0x40; }
  bool waits_for_unlock() const { return flags & 0x20; }
};

/// A 5250 display terminal. Records from the host go in. Records for the
/// host come out of take_output().
class Terminal5250 {
 public:
  /// The settings of the terminal.
  struct Options {
    Model5250 model = {"3179-2"};
    /// The host code page. It must live longer than the terminal.
    const CodePage* codepage = CodePage::find(37);
  };

  /// @param options  The settings.
  explicit Terminal5250(Options options);

  /// Go back to the state after power-on.
  void reset();
  /// Do a record from the host.
  void receive(const Record5250& record);

  /// Do the function of a key.
  void key(Key key);
  /// Type a character.
  void type(char32_t character);
  /// Do the function of a mouse button.
  void mouse(const MouseEvent& event);
  /// Move the cursor to a position. This does not press a button. The field
  /// with the cursor can have an error, then the cursor stays there.
  void move_to(int position);

  /// Return the next record for the host.
  /// @return No value if there is none.
  std::optional<Record5250> take_output();
  /// Return true one time after the host sounds the alarm.
  bool take_alarm() { return std::exchange(alarm_, false); }

  /// Return true while the host works. Keys must wait.
  bool is_busy() const { return locked_ && state_ == State::Normal; }
  /// Return true if keys wait while the host works. The host can stop this.
  bool keeps_keys() const { return buffering_ & kKeepKeys; }
  /// Return true if an operator error is on the screen.
  bool has_error() const { return state_ == State::Error || state_ == State::ErrorHelp; }
  /// Return true while the system request line is open.
  bool in_system_request() const { return state_ == State::SystemRequest; }
  /// Return the number of the last operator error. 0 is an error from the host.
  int error_code() const { return error_code_; }
  /// Return true if the host has a message for the user.
  bool message_waiting() const { return message_waiting_; }

  Screen5250& screen() { return screen_; }
  const Screen5250& screen() const { return screen_; }

 private:
  /// The bits that the host sets to keep the keys of the user.
  static constexpr std::uint8_t kKeepKeys = 0x03;

  /// The states of the keyboard.
  enum class State : std::uint8_t {
    Normal,
    Error,          ///< The user must press Reset.
    ErrorHelp,      ///< The user pressed Help in an error. The host must answer.
    SystemRequest,  ///< The user types in the system request line.
  };
  /// A Read command that waits for the user.
  struct PendingRead {
    std::uint8_t command = 0, control1 = 0, control2 = 0;
  };
  /// A key that sends data.
  struct Request {
    std::uint8_t aid = 0;
    bool with_data = false;
    std::uint8_t second_aid = 0;  ///< For two mouse events: the code from the host.
    int first_position = 0;       ///< For two mouse events: the position of the first one.
  };
  /// The system request line, and what it replaces.
  struct SystemRequestLine {
    Bytes text;
    int at = 0;  ///< The character with the cursor.
    int cursor = 0;
    State state = State::Normal;
    std::vector<Cell5250> line;
    int line_start = 0;
  };

  // The commands.
  void command(Reader5250& in);
  void clear_unit(ScreenSize size);
  void clear_format();
  void write_to_display(Reader5250& in);
  void write_error(Reader5250& in, bool window);
  void roll(Reader5250& in);
  void read_fields(ReadFormat5250 format, const Request& request);
  void read_screen(bool extended);
  void save(bool partial);
  void restore(Reader5250& in);
  Bytes image();
  void archive(Archive& archive);
  void structured_field(ByteView field);
  void customize(ByteView field);
  void send_query_reply();
  void send_state_reply();

  // The state.
  void lock();
  void unlock(bool move_cursor);
  void use_control1(std::uint8_t control);
  void use_control2(std::uint8_t control, bool move_cursor);
  void send(Bytes data, Opcode5250 opcode = Opcode5250::None, std::uint8_t flags = 0);
  void send_error(std::uint32_t sense);
  bool sends_data(std::uint8_t aid) const;
  void request(std::uint8_t aid, bool keep_scroll = false);
  void request(const Request& request);
  void serve();
  int error_row() const;
  void show_error(int code);
  void forget_position();
  void update_controls();

  // The keys.
  void reset_key();
  void system_request_key(Key key);
  void open_system_request();
  void close_system_request();
  void show_system_request();
  void edit_key(Key key);
  void arrow_key(Key key);
  void tab_key();
  void back_tab_key();
  void field_exit(Key key);
  void duplicate();
  void insert_code(std::uint8_t code);
  void use_put_result(int index, PutResult5250 result);
  void select_with_pen(int position);
  bool use_event(int index, const ControlEvent& event);
  int function_key_aid(int number) const;

  // The rules for fields.
  int editable_field();
  bool can_leave(int index);
  bool in_same_field(int position) const;
  bool can_leave_to_send();
  bool can_send();
  void advance(int index, bool automatic);
  void adjust(int index, int count, bool negative);
  bool has_correct_check_digit(int index) const;
  void error_at_field(int index, int code);

  // The mouse.
  void press(int position);
  const MouseButton5250* find_button(std::uint8_t event) const;
  void button_event(const MouseButton5250& button, int position);

  Options options_;
  std::vector<ScreenSize> sizes_;
  Screen5250 screen_;
  State state_ = State::Normal;
  bool locked_ = true;
  int error_code_ = 0;
  std::optional<bool> late_unlock_;  ///< An unlock that waits for Reset. True if it moves the cursor.
  std::optional<PendingRead> pending_read_;
  std::optional<Request> request_;
  std::optional<Bytes> partial_image_;
  SystemRequestLine system_request_;
  bool message_waiting_ = false;
  bool alarm_ = false;
  std::uint8_t buffering_ = kKeepKeys;  ///< The keystroke buffering settings from the host.
  std::uint8_t cursor_style_ = 0;  ///< The cursor settings from the host.
  int active_field_ = -1;          ///< The start of the field that the user changes now.
  bool exit_required_ = false;     ///< True after the last character of a field that needs a field exit key.
  int drawn_cursor_ = 0;           ///< The cursor when the controls were drawn.

  std::vector<MouseButton5250> buttons_;
  std::optional<std::pair<MouseButton5250, int>> first_event_;   ///< A first mouse event and its position.
  std::optional<std::pair<MouseButton5250, int>> waiting_event_;  ///< An event that waits for the keyboard.
  int press_position_ = -1;
  std::deque<Record5250> output_;
};

}  // namespace openpcomm
