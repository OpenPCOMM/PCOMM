// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the Host Access Class Library that the automation objects,
// the scripts and the C++ classes share. Positions start with 0 here.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/api_client.h"

namespace openpcomm {

/// An error of a host access function, with a text for the user.
class HostAccessError : public std::runtime_error {
 public:
  /// @param result  The result of the emulator.
  explicit HostAccessError(ApiResult result);
  /// @param text  A sentence for the user.
  HostAccessError(ApiResult result, const std::string& text) : std::runtime_error(text), result_(result) {}

  ApiResult result() const { return result_; }

 private:
  ApiResult result_;
};

/// The data that each position of a screen has. The numbers are the ones of
/// the automation objects.
enum class HostPlane : std::uint8_t { All, Text, Color, Field, ExtendedField };

/// Return the color byte of a position: the background in the high bits, and
/// the foreground.
std::uint8_t color_code(const ApiCell& cell);
/// Return the extended attribute byte of a position. Its bits are different
/// for each type of session.
std::uint8_t extended_code(const ApiView& view, const ApiCell& cell);
/// Return true if the code of a position in a plane is correct.
/// @param wanted  The code. In the text plane, it is an ASCII character.
/// @param mask    The bits to look at.
/// @param plane   The plane. HostPlane::All accepts each plane.
bool has_code(const ApiView& view, int position, std::uint8_t wanted, std::uint8_t mask, HostPlane plane);

/// A rectangle of a screen, with its last row and its last column.
struct HostArea {
  int top = 0, left = 0, bottom = 0, right = 0;
};

/// Return a position for a row and a column that start with 1. A negative
/// number starts at the opposite side: the row -1 is the last one.
/// @return No value if they are not on the screen.
std::optional<int> position_of(const ApiView& view, int row, int column);

/// Return characters of a screen. An empty position is a blank.
/// @param start   The first position.
/// @param length  The number of positions. The text ends at the end of the screen.
std::u32string text_of(const ApiView& view, int start, int length);
inline std::u32string text_of(const ApiView& view) { return text_of(view, 0, view.size()); }
/// Return the rows of a rectangle without a separator.
std::u32string text_of(const ApiView& view, const HostArea& area);
/// Return true if a text contains a different one.
bool contains(std::u32string_view text, std::u32string_view wanted, bool any_case);
/// Find a text on a screen.
/// @param start     The first position to look at, or the last one if `back` is true.
/// @param back      True to look from the position to the start of the screen.
/// @param any_case  True if `a` and `A` are the same.
/// @return The position, or no value.
std::optional<int> find_text(const ApiView& view, std::u32string_view wanted, int start, bool back, bool any_case = false);
/// Return true if a text starts at a position.
bool has_text_at(const ApiView& view, std::u32string_view wanted, int position, bool any_case);

/// Find a field from the position of a different one.
/// @param which     One or two characters: blank or T for the field of the
///                  position, P for the one before, N for the one after. With
///                  a second P or U, the field must be protected or not.
/// @param position  A position in the first field.
/// @return The index, or no value if there is no such field or if `which` is
///         not correct.
std::optional<int> find_field(const ApiView& view, std::string_view which, int position);

/// The causes that the objects give for a locked keyboard.
enum class HostInhibit : std::uint8_t { None, SystemWait, CommunicationCheck, ProgramCheck, MachineCheck, Other };
HostInhibit inhibit_of(const OperatorInfo& info);
/// Return true if the field of the cursor accepts only numbers.
bool is_numeric(const ApiView& view);
/// Return true if the host shows its first screen.
bool is_application_ready(const ApiView& view);
/// Return the name of a type of session, for example DISP3270.
const char* connection_type(SessionType type);

/// The marks of a screen. A program gives the marks, and the emulator finds
/// the screen.
class ScreenDescription {
 public:
  void add_attribute(std::uint8_t code, int row, int column, HostPlane plane);
  void set_cursor(int row, int column);
  void set_fields(int count) { fields_ = count; }
  void set_input_fields(int count) { inputs_ = count; }
  /// @param ready  True if the screen must accept input.
  void set_ready(bool ready) { ready_ = ready; }
  /// Add a text.
  /// @param row     The row from 1, or 0 for each place. Then the column has no effect.
  void add_text(std::u32string text, int row, int column, bool any_case);
  /// Add a text in a rectangle. Its rows and columns start with 1.
  void add_text(std::u32string text, const HostArea& area, bool any_case);
  void clear() { *this = {}; }

  /// Return true if all marks are on a screen.
  bool matches(const ApiView& view) const;

 private:
  struct Attribute {
    std::uint8_t code;
    int row, column;
    HostPlane plane;
  };
  struct Text {
    std::u32string text;
    HostArea area;  ///< Row 0 is for each place. A bottom of 0 is for one place.
    bool any_case;
  };
  std::vector<Attribute> attributes_;
  std::vector<Text> texts_;
  std::optional<std::pair<int, int>> cursor_;
  std::optional<int> fields_, inputs_;
  bool ready_ = false;
};

/// Return the text of ApiOperation::Transfer.
/// @param local    The name of the file on this computer.
/// @param host     The name of the file on the host.
/// @param options  The options of the host. They can start with a parenthesis.
std::string transfer_command(const std::string& local, const std::string& host, const std::string& options);

/// Return the code of EHLLAPI for the end of a file transfer.
int transfer_code(const ApiProgress& progress);

/// The connection of a program to one session. Each function that cannot do
/// its work gives a HostAccessError.
class HostLink {
 public:
  using Time = std::optional<std::chrono::milliseconds>;  ///< No value is for no limit.
  using Condition = std::function<bool(const ApiView&)>;

  /// @param transport  The transport. It must live longer than the object.
  /// @param client     The number of the program. Refer to ApiRequest.
  /// @param letter     The session, or 0 to select it later.
  HostLink(ApiTransport& transport, std::uint64_t client, char letter = 0) : client_(transport, client), letter_(letter) {}

  /// Select the session. An object can do this only one time.
  void select(char letter);
  /// Return the letter of the session, or 0.
  char letter() const { return letter_; }
  ApiClient& client() { return client_; }

  /// Return the data of the session. If it stopped, only the letter is there.
  ApiSession session();
  /// Return true if the session operates.
  bool is_active() { return client_.describe(letter_).has_value(); }
  /// Return the screen.
  ApiView view();
  /// Connect to the host, or disconnect.
  void connect(bool connect);
  /// Move the cursor.
  void point(int position);
  /// Write a text into fields. The cursor stays.
  void write(const std::string& text, int position);
  /// Write a text into a field and erase the remaining part of the field.
  /// @param length  The length of the field. The text ends there.
  void fill(std::u32string_view text, int position, int length);
  /// Do keys. While the host works, the function waits.
  /// @param text  A text with the names of keys, for example `user[tab]`.
  void send_keys(const std::string& text);
  /// Play a macro and wait for its end.
  void play(const std::string& name);

  /// Wait for a condition.
  /// @param condition  Looks at the screen.
  /// @param limit      The longest time.
  /// @param ready      True to wait then until the keyboard accepts input.
  /// @return False if the time ended, or after cancel_waits().
  bool wait(const Condition& condition, Time limit, bool ready = false);
  /// Only wait.
  void pause(std::chrono::milliseconds time);
  /// End each wait of this object. Call it from a different thread.
  void cancel_waits() { ++cancels_; }

  /// Return the state of the window.
  ApiWindow window();
  /// Change the window.
  void set_window(const ApiWindow& window);
  /// Set the title, or the usual title if the text is empty.
  void rename(const std::string& title);

  /// Move a file and wait for its end.
  /// @param options  The options of the host.
  /// @return The code of EHLLAPI. 3 is for a correct transfer.
  int transfer(bool send, const std::string& local, const std::string& host, const std::string& options);

 private:
  ApiReply request(ApiOperation operation, int first = 0, const std::string& text = {});
  void check(ApiResult result) const;

  ApiClient client_;
  char letter_;
  std::atomic<unsigned> cancels_{0};
};

/// A watch for the events of one session.
class HostWatch {
 public:
  /// An event of a watch.
  struct Event {
    int changes = 0;         ///< The ApiChange values.
    std::uint32_t key = 0;   ///< For ApiWatch::Keys.
  };

  /// Start the watch. It stops with the object.
  /// @param client   The number of the program. A program can have only one
  ///                 watch of each type with the same number.
  /// @param letter   The session.
  /// @param changes  The changes to look at, or the largest number of keys.
  HostWatch(ApiTransport& transport, std::uint64_t client, char letter, ApiWatch watch, int changes);
  ~HostWatch();
  HostWatch(const HostWatch&) = delete;
  HostWatch& operator=(const HostWatch&) = delete;

  /// Return the next event. The function does not wait.
  std::optional<Event> next();
  /// Give a key back to the session.
  void pass(const Event& event);
  /// Return true if the session stopped. Then there are no more events.
  bool ended() const { return ended_; }

 private:
  ApiClient client_;
  char letter_;
  ApiWatch watch_;
  bool ended_ = false;
};

/// Return the name of a key for send_keys(), for example `[enter]`, or a
/// character.
std::string host_key_name(std::uint32_t code);

/// Start a session.
/// @param parameters  For example `PROFILE='a b.ws' CONNNAME=E WINSTATE=MIN`.
/// @return The letter.
char start_session(ApiClient& client, const std::string& parameters);
/// Stop a session and wait until it is not there.
/// @param parameters  For example `SAVEPROFILE=NO`.
void stop_session(ApiClient& client, char letter, const std::string& parameters);

}  // namespace openpcomm
