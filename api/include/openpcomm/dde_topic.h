// SPDX-License-Identifier: AGPL-3.0-only
// The conversations of dynamic data exchange (DDE), without the messages of
// Windows. The names and the data are from the public manual of the emulator
// programming interfaces.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/api_client.h"
#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// The formats of the clipboard that the conversations use: text, and a
/// structure of numbers.
inline constexpr int kDdeText = 1, kDdeStructure = 0x81;

/// The codes of the answers. Each function uses 1 to 5 for its own errors.
/// The codes of CONV have their number in the high byte.
enum DdeCode : int {
  kDdePending = -1,  ///< The answer comes later, from DdeTopic::finish().
  kDdeOk = 0,
  kDdeBadFormat = 6,
  kDdeTruncated = 7,  ///< The text is in the field, but not all of it.
  kDdeError = 9,
  kDdeBadConversion = 0x0200,
  kDdeBadConversionFormat = 0x0600,
  kDdeConversionError = 0x0900,
  kDdeNoSpace = 0x1000,
};

/// What the conversations need from the system.
class DdeSystem {
 public:
  virtual ~DdeSystem() = default;
  /// Return the transport to the emulator. It does not wait.
  virtual ApiTransport& transport() = 0;
  virtual std::uint64_t new_client() = 0;
  /// Return the code page for the text of the programs.
  virtual const PcCodePage& code_page() = 0;
  /// Read the start of memory that a program shares.
  /// @param name  The name of the memory.
  /// @return No value if there is no such memory.
  virtual std::optional<Bytes> read_shared(const std::string& name, std::size_t size) = 0;
  /// Write to the start of memory that a program shares.
  virtual bool write_shared(const std::string& name, ByteView data) = 0;
};

/// An item with its parameters, for example `EPS(100, 80, 1)`. A command has
/// the same form.
struct DdeItem {
  struct Parameter {
    std::string text;
    bool quoted = false;
  };
  std::string name = {};  ///< In upper case.
  std::vector<Parameter> parameters = {};

  /// Read the text of an item.
  /// @return No value if the parentheses or the quotation marks are not
  ///         correct.
  static std::optional<DdeItem> parse(std::string_view text);
  /// Return a parameter as a number.
  std::optional<int> number(std::size_t index) const;
  /// Return the text of a parameter, or an empty text.
  std::string text(std::size_t index) const { return index < parameters.size() ? parameters[index].text : std::string(); }
};

/// The answer to a request for data.
struct DdeAnswer {
  int code = kDdeOk;
  Bytes data = {};
};

/// Data that a program gets because it started a link.
struct DdeNotice {
  std::string item;
  int format = kDdeText;
  bool wants_answer = false;
  std::optional<Bytes> data;  ///< No value if the program asks for the data later.
};

/// One conversation with a program. The base class keeps the links. No
/// function waits. The items have no case.
class DdeTopic {
 public:
  /// @param system  The system. It must live longer than the conversation.
  explicit DdeTopic(DdeSystem& system) : system_(system) {}
  virtual ~DdeTopic() = default;
  DdeTopic(const DdeTopic&) = delete;
  DdeTopic& operator=(const DdeTopic&) = delete;

  /// Return the data of an item.
  DdeAnswer request(const std::string& item, int format);
  /// Use data for an item.
  /// @return A code.
  int poke(const std::string& item, int format, ByteView data);
  /// Do a command.
  /// @param command  For example `[WINDOW(HIDE)]`.
  virtual int execute(const std::string& command);
  /// Return the code of the work that had no answer before.
  /// @return No value if it did not end.
  virtual std::optional<int> finish() { return kDdeOk; }

  /// Start a link: the program gets data after each change.
  /// @param deferred       True if the program gets only a message.
  /// @param wants_answer   True if the program answers each message. The next
  ///                       one comes after the answer.
  int advise(const std::string& item, int format, bool deferred, bool wants_answer);
  /// Stop a link, or all links if the text is empty.
  int unadvise(const std::string& item);
  /// Learn that the program answered a notice.
  virtual void answered(const std::string& item);
  /// Return the data that changed. Call it some times each second.
  std::vector<DdeNotice> poll();
  bool has_links() const { return !links_.empty(); }
  /// Return true if the session stopped. Then the conversation must end.
  virtual bool ended() { return false; }

 protected:
  /// A link of the program.
  struct Link {
    std::string text;  ///< The item as the program wrote it.
    DdeItem item;
    int format = kDdeText;
    bool deferred = false;
    bool wants_answer = false;
    bool waiting = false;  ///< The program did not answer yet.
    bool changed = false;
    Bytes last = {};       ///< The data that the program knows.
  };

  virtual DdeAnswer get(const DdeItem& item, int format) = 0;
  virtual int set(const DdeItem&, int, ByteView) { return kDdeError; }
  /// Start the watch for a link.
  virtual int start(Link&) { return kDdeError; }
  virtual void stop(const Link&) {}
  /// Look for events before next().
  virtual void look() {}
  /// Return the new data for a link, or no value if nothing changed.
  virtual std::optional<Bytes> next(Link&) { return std::nullopt; }

  std::vector<Link>& links() { return links_; }
  DdeSystem& system() { return system_; }

 private:
  std::vector<Link>::iterator find(const std::string& item);

  DdeSystem& system_;
  std::vector<Link> links_;
};

/// Change text between ASCII and EBCDIC for the item CONV.
/// @param data  The structure of the program: the names of two shared
///              memories, the direction and the sizes.
/// @param page  The number of the code page of the host.
int convert_for_dde(DdeSystem& system, ByteView data, int page);

/// A change that a program wants in the menu of a session window.
struct DdeMenuChange {
  enum class Kind { Insert, Change, Append, Delete, Remove };
  Kind kind = Kind::Insert;
  std::uint32_t menu = 0;     ///< The popup menu, or 0 for the menu bar.
  std::uint32_t command = 0;  ///< The new command, or a popup menu for the menu bar.
  std::uint32_t place = 0;    ///< The position of the item or its command.
  bool by_position = false;
  bool separator = false;
  int state = 0;              ///< The values kChecked and the next ones.
  std::string text = {};      ///< In the code page of Windows.

  static constexpr int kGrayed = 1, kDisabled = 2, kChecked = 8, kBarBreak = 0x20, kBreak = 0x40;
};

/// The menu of a session window, as a conversation sees it.
class DdeMenu {
 public:
  virtual ~DdeMenu() = default;
  /// Make an empty popup menu.
  /// @return Its number, or 0 if there is an error.
  virtual std::uint32_t create() = 0;
  /// @return False if the parameters are not correct.
  virtual bool change(const DdeMenuChange& change) = 0;
  /// Permit the input of the user, or prevent it.
  virtual void enable(bool enable) = 0;
  /// Return false after the session stopped.
  virtual bool active() = 0;
  /// Set the function that gets the command that the user selected.
  virtual void set_select_handler(std::function<void(std::uint32_t)> handler) = 0;
};

/// Return the letter of the session if a topic is for its menu, for example
/// 3270MenuSA.
std::optional<char> dde_menu_session(std::string_view topic);
/// Start a conversation about the menu of a session.
std::unique_ptr<DdeTopic> make_dde_menu_topic(DdeSystem& system, std::unique_ptr<DdeMenu> menu, bool old);

/// Return true if a name of an application is one of this emulator:
/// IBM327032 and IBM525032, or IBM3270 and IBM5250 for 16-bit programs.
bool is_dde_application(std::string_view name);
/// Return the name of the application for a session.
/// @param old  True for 16-bit programs.
std::string dde_application(SessionType type, bool old);
/// Return the topics that a program can use now.
/// @param sessions  The sessions of the emulator.
std::vector<std::string> dde_topics(const std::vector<ApiSession>& sessions);
/// Start a conversation.
/// @param topic  For example System, SessionA, SessA_link or LUA_program.
/// @param old    True for a 16-bit program. Some structures are different.
/// @return A null pointer if there is no such topic.
std::unique_ptr<DdeTopic> make_dde_topic(DdeSystem& system, std::string_view topic, bool old);

}  // namespace openpcomm
