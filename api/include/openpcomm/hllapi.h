// SPDX-License-Identifier: AGPL-3.0-only
// The functions of EHLLAPI. The entry points of the DLLs call this class.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/api_client.h"
#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// What EHLLAPI needs from Windows.
class HllapiSystem : public ApiTransport {
 public:
  /// An event object that the emulator can find with its name.
  struct Event {
    std::uint32_t handle = 0;
    std::string name;
  };
  /// Return the code page for the text of the program.
  virtual const PcCodePage& code_page() const = 0;
  /// Return the number of the message that tells a program about an event.
  virtual std::uint32_t message() = 0;
  /// Make an event object.
  virtual Event make_event() = 0;
  virtual void signal_event(std::uint32_t handle) = 0;
  virtual void reset_event(std::uint32_t handle) = 0;
  virtual void close_event(std::uint32_t handle) = 0;
  /// Post a message to a window of the program.
  virtual void post(std::uint64_t window, std::uint32_t message, std::uint64_t wparam, std::uint32_t lparam) = 0;
  /// Get memory that a program can find with 32 bits.
  /// @return The address, or 0.
  virtual std::uint32_t allocate(std::size_t size) = 0;
  virtual void release(std::uint32_t address) = 0;
  /// Return the memory at an address.
  virtual std::uint8_t* memory(std::uint32_t address) = 0;
};

/// The return codes of the functions.
namespace hllapi_code {
enum : int {
  kOk = 0, kNotConnected = 1, kParameter = 2, kTransferComplete = 3, kBusy = 4, kInhibited = 5, kTruncated = 6,
  kBadPosition = 7, kNotStarted = 8, kSystemError = 9, kNotSupported = 10, kUnavailable = 11, kSessionStopped = 12,
  kUndefinedKey = 20, kAreaUpdate = 21, kScreenUpdate = 22, kBothUpdate = 23, kNotFound = 24, kNoKey = 25,
  kEvent = 26, kCancelled = 27, kNoLength = 28, kKeysLost = 31, kLostContact = 36,
  kNotComplete = 38, kOneDevice = 39, kRequestsLost = 40, kBufferInUse = 41, kNoRequest = 42, kLocked = 43, kPrintComplete = 44,
  kCicsComplete = 101, kBadSession = 9998, kBadOption = 9999,
};
}  // namespace hllapi_code

/// The options that function 9 sets.
struct HllapiOptions {
  enum class Attributes : std::uint8_t { Blank, Code, Null };
  enum class Waiting : std::uint8_t { Timed, Long, None };

  bool end_sign = false;  ///< STREOT: a character ends each text.
  char end = '\0';
  char escape = '@';
  bool search_from = false;
  bool search_back = false;
  Attributes attributes = Attributes::Blank;
  bool interrupt_pause = false;
  bool quiet = false;
  int timeout = 0;  ///< For a file transfer, in seconds. 0 is the usual time.
  bool auto_reset = true;
  bool jump = false;  ///< CONPHYS: a connection also selects the window.
  Waiting waiting = Waiting::Timed;
  bool extended = false;   ///< EAB: an attribute comes with each character.
  bool translate = false;  ///< XLATE: the attribute has the colors of a PC.
  bool blank = true;
  bool configured_size = true;
  bool show_hidden = true;
  bool put_extended = false;
  bool retry = true;
  ApiSharing sharing = ApiSharing::WriteSuper;
  std::string key;

  /// Use the options in a text.
  /// @param text   The options, with commas or blanks between them.
  /// @param count  Gets the number of correct options.
  /// @return False if an option is not known.
  bool set(std::string_view text, int& count);

 private:
  bool set_one(const std::string& word);
};

/// One program that uses EHLLAPI, with its connection and its options. In
/// the standard interface, each thread has its own object. In the enhanced
/// interface, a process has one.
class Hllapi {
 public:
  /// The two forms of the data.
  enum class Layout : std::uint8_t {
    Standard,  ///< 16-bit numbers without space between them.
    Enhanced,  ///< 32-bit numbers, and a session ID of 4 bytes.
  };

  /// @param system  Windows. It must live longer than the object.
  /// @param client  The number of the program. Refer to ApiRequest.
  Hllapi(HllapiSystem& system, std::uint64_t client, Layout layout);
  ~Hllapi();
  Hllapi(const Hllapi&) = delete;
  Hllapi& operator=(const Hllapi&) = delete;

  /// Do a function.
  /// @param function  The number.
  /// @param data      The data string, which the function can change.
  /// @param length    The length, which the function can change.
  /// @param position  The position on the screen. Gets the return code.
  void call(int function, char* data, int& length, int& position);

  /// Use the connection and the options of a different object, which has the
  /// same client number. Then a thread can do a function in the background.
  void continue_from(const Hllapi& other) {
    connected_ = other.connected_;
    options_ = other.options_;
  }
  /// Send the events of the next functions as messages to a window.
  /// @param notice  The message, or no value for the way in the data string.
  void set_notice(std::optional<ApiNotice> notice) { notice_ = std::move(notice); }
  /// Return the session of the last file transfer, or 0.
  char transfer_session() const { return transfer_session_; }

  const HllapiOptions& options() const { return options_; }
  /// Return the session of the last Connect Presentation Space, or 0.
  char connected() const { return connected_; }

 private:
  class Data;
  /// The values of one call.
  struct Call {
    char* data;
    int& length;
    int position;
  };
  using Function = int (Hllapi::*)(Call&);
  static Function find(int number);

  /// A watch for events that the program started.
  struct Watch {
    std::uint32_t event = 0;  ///< The event object, or 0.
    int task = 0;
  };
  /// A request for structured fields that the program did not complete.
  struct FieldRequest {
    int number = 0;
    int function = 0;  ///< 126 or 127.
    char session = 0;
    int device = 0;
    std::uint32_t buffer = 0;
    std::uint32_t data = 0;  ///< The address of the data string.
    int length = 0;
    std::uint32_t event = 0;
    int code = 0;  ///< The code of a write.
  };

  // The functions, in the order of their numbers.
  int connect(Call& call);
  int disconnect(Call& call);
  int send_key(Call& call);
  int wait(Call& call);
  int copy_screen(Call& call);
  int search_screen(Call& call);
  int query_cursor(Call& call);
  int copy_screen_part(Call& call);
  int set_options(Call& call);
  int query_sessions(Call& call);
  int reserve(Call& call);
  int release(Call& call);
  int copy_area(Call& call);
  int query_attribute(Call& call);
  int write_screen(Call& call);
  int pause(Call& call);
  int query_system(Call& call);
  int reset(Call& call);
  int query_session(Call& call);
  int start_updates(Call& call);
  int query_updates(Call& call);
  int stop_updates(Call& call);
  int search_field(Call& call);
  int find_field_position(Call& call);
  int find_field_length(Call& call);
  int write_field(Call& call);
  int copy_field(Call& call);
  int set_cursor(Call& call);
  int start_close(Call& call);
  int query_close(Call& call);
  int stop_close(Call& call);
  int query_more_attributes(Call& call);
  int start_keys(Call& call);
  int get_key(Call& call);
  int answer_key(Call& call);
  int stop_keys(Call& call);
  int lock_screen(Call& call);
  int lock_window(Call& call);
  int start_communication(Call& call);
  int query_communication(Call& call);
  int stop_communication(Call& call);
  int send_file(Call& call);
  int receive_file(Call& call);
  int cancel_file(Call& call);
  int convert_position(Call& call);
  int connect_window(Call& call);
  int disconnect_window(Call& call);
  int query_window_place(Call& call);
  int window_status(Call& call);
  int rename_task(Call& call);
  int rename_window(Call& call);
  int play_macro(Call& call);
  int open_fields(Call& call);
  int close_fields(Call& call);
  int query_buffer(Call& call);
  int allocate_buffer(Call& call);
  int free_buffer(Call& call);
  int complete_request(Call& call);
  int read_fields(Call& call);
  int write_fields(Call& call);

  bool enhanced() const { return layout_ == Layout::Enhanced; }
  char session_of(const Data& data) const;
  std::optional<std::string_view> text_of(const Call& call) const;
  int look(ApiView& view);
  int open(char session);
  int start_watch(Call& call, ApiWatch watch, int option_place, int function);
  int query_watch(Call& call, ApiWatch watch, int& events);
  int stop_watch(Call& call, ApiWatch watch);
  void forget_watch(char session, ApiWatch watch);
  int lock(Call& call, ApiLock lock);
  int transfer(Call& call, bool send);
  int rename(Call& call, ApiName name, int longest);
  int search(const ApiView& view, std::string_view wanted, int first, int last, int from, int& length) const;
  int copy(const ApiView& view, int start, int count, char* out, int space) const;
  char byte_of(const ApiCell& cell) const;
  std::uint8_t extended_of(const ApiView& view, const ApiCell& cell) const;
  int state_of(const ApiView& view) const;
  int find_field(const ApiView& view, const char* which, int position, int& found) const;
  int press_text(char session, int position, std::string_view text, int count);
  bool interrupted();
  int start_fields(Call& call, int function);
  int transfer_fields(const FieldRequest& request);
  std::uint8_t* buffer(std::uint32_t address, std::size_t& size);
  void drop_requests(char session);

  HllapiSystem& system_;
  ApiClient client_;
  Layout layout_;
  HllapiOptions options_;
  char connected_ = 0;
  char transfer_session_ = 0;
  std::optional<ApiNotice> notice_;
  std::vector<char> windows_;  ///< The sessions of Connect Window Services.
  std::map<std::pair<char, ApiWatch>, Watch> watches_;
  int next_task_ = 1;
  std::map<std::uint32_t, std::size_t> buffers_;
  std::set<std::pair<char, int>> devices_;  ///< The sessions and the IDs of Connect for Structured Fields.
  std::vector<FieldRequest> requests_;
  int next_request_ = 1;
};

/// Return the code of EHLLAPI for a result.
int hllapi_code_of(ApiResult result);

}  // namespace openpcomm
