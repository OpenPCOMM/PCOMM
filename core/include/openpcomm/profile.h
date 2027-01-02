// SPDX-License-Identifier: AGPL-3.0-only
// The saved settings of a session and of a group of sessions.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/ftp_settings.h"
#include "openpcomm/hotspot.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/keyboard_map.h"
#include "openpcomm/print_settings.h"
#include "openpcomm/printer_device.h"
#include "openpcomm/printer_link.h"
#include "openpcomm/sna_settings.h"
#include "openpcomm/printer_session.h"
#include "openpcomm/screen.h"
#include "openpcomm/session.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"
#include "openpcomm/session_vt.h"
#include "openpcomm/table.h"
#include "openpcomm/tls_settings.h"
#include "openpcomm/toolbar_layout.h"
#include "openpcomm/transfer_settings.h"

namespace openpcomm {

/// How the cursor looks.
enum class CursorShape : std::uint8_t { Underline, HalfBlock, Block };
/// The lines through the cursor.
enum class RuleLines : std::uint8_t { None, Horizontal, Vertical, Cross };

/// The settings of a session window.
struct Appearance {
  using Colors = std::array<std::uint32_t, kColorCount>;

  std::string font = "Courier New";
  bool automatic_font = true;  ///< The font fills the window.
  int font_height = 16;        ///< The height in pixels, if it is not automatic.
  Colors colors = default_colors();  ///< Red, green and blue as 0xRRGGBB.
  CursorShape cursor = CursorShape::Underline;
  bool cursor_blink = true;
  RuleLines rule_lines = RuleLines::None;
  bool toolbar = true;
  bool response_time = false;  ///< The status bar shows how fast the host answers.
  bool status_bar = true;
  /// The place of the window: left, top, width and height. The width 0 is
  /// for a place that Windows selects.
  std::array<int, 4> window{};
  bool menu_bar = true;
  bool sound = true;           ///< The alarm of the host makes a sound.
  std::string title;           ///< The title of the window, or an empty text for the name of the profile.
  bool title_letter = true;    ///< The title starts with the letter of the session.
  bool title_size = true;      ///< The title has the size of the screen.
  bool title_host = true;      ///< The title has the text that the host sends for it.
  std::string icon_file;       ///< A file with the icon of the window, or an empty text.
  bool full_screen = false;    ///< The session starts as a full screen.
  bool full_screen_bars = false;  ///< The bars and the menu stay on a full screen.
  std::string toolbar_file;  ///< A toolbar file, or an empty text for the standard toolbar.
  ToolbarStyle toolbar_style = ToolbarStyle::PicturesAndText;

  bool operator==(const Appearance&) const = default;

  /// Return the colors of a new session.
  static Colors default_colors();
};

/// Where the functions of the keys come from.
struct KeyboardSettings {
  KeyboardLayout layout = KeyboardLayout::Standard;
  /// The path of a keyboard file, or an empty text. With a file, the layout
  /// has no function.
  std::string file;
  bool operator==(const KeyboardSettings&) const = default;
};

/// The types of sessions.
enum class SessionType : std::uint8_t { Display3270, Display5250, DisplayVt, Printer3270, Printer5250 };

/// Return true if the session is a printer of the host.
constexpr bool is_printer(SessionType type) { return type == SessionType::Printer3270 || type == SessionType::Printer5250; }

/// The parts that a program has for its sessions.
struct ProgramFeatures {
  bool printer = true;  ///< The program can print the jobs of a host.
  bool vt = true;   ///< The program has a window for a VT display.
  bool tls = true;  ///< The program can make a secure connection.
  bool sna = true;  ///< The program has the SNA connections.
};

/// The settings of the edit functions.
struct EditSettings {
  bool only_marked = false;  ///< Do not copy the full screen if there is no marked block.
  bool keep_mark = false;    ///< The block stays marked after an edit function.
  bool auto_copy = false;    ///< Copy each block when the user marks it with the mouse.
  PasteRules paste;
  TableRules table;  ///< How a copied block becomes cells in a spreadsheet.

  bool operator==(const EditSettings&) const = default;
};

/// The settings of the keypad and of the mouse.
struct PointerSettings {
  std::string keypad_file;  ///< A keypad file, or an empty text for the standard keypad.
  std::string mouse_file;   ///< A mouse file, or an empty text for the standard functions.
  /// A click in a field for the light pen selects it, without a key.
  bool light_pen = false;
  HotspotSettings hotspots;

  bool operator==(const PointerSettings&) const = default;
};

/// The settings of one session. The file format is the one of the `.ws`
/// files that users already have. The settings that this format does not
/// have are in the section [OpenPCOMM].
struct Profile {
  SessionType type = SessionType::Display3270;
  std::string host;
  int port = 23;
  bool auto_connect = true;
  bool auto_reconnect = true;
  KeepAlive keep_alive;
  TlsSettings tls;
  SnaSettings sna;  ///< If it is active, the connection is not Telnet.
  /// The names of LUs or of 5250 devices to try, with spaces between them.
  std::string lu_names;
  ScreenSize screen_size;
  int code_page = 37;
  bool tn3270e = true;
  bool host_graphics = true;  ///< A 3270 host can load symbols and draw graphics.
  /// The host application for express logon on a 3270 display, or an empty
  /// text.
  std::string express_application;
  // These settings are only for a 5250 display.
  std::string associated_printer;
  bool enhanced = true;  ///< True if the host can use windows and controls.
  /// The automatic sign-on, if it has a user name. The file never has the
  /// password.
  SignOn sign_on;
  /// The settings of a VT display. Its size here has no function.
  SessionVt::Options vt;
  Appearance appearance;
  KeyboardSettings keyboard;
  EditSettings edit;
  PointerSettings pointer;
  PrintSettings print;
  TransferSettings transfer;
  FtpSettings ftp;
  /// How a printer session makes pages from the jobs of the host.
  HostPrintOptions host_print;
  /// The device of a 5250 printer session.
  PrinterDevice printer_device = default_printer_device();
  /// The printer session of a display session.
  PrinterLink printer_link;
  /// The display that a 3270 printer session belongs to, or an empty text.
  /// The file does not have it.
  std::string display_lu;
  /// The macro that starts when the user connects, or an empty text.
  std::string start_macro;
  /// True if other programs can use the session with the programming
  /// interfaces.
  bool permits_programs = true;
  bool save_on_exit = false;  ///< Save the changes without a question.

  bool operator==(const Profile& other) const;

  /// Read the settings of a file.
  static Profile read(const IniFile& file);
  /// Write the settings that are different from the ones in the file.
  void write(IniFile& file) const;
  /// Return the name or the address of the host for the user. An empty text
  /// tells that the session cannot connect.
  const std::string& host_name() const { return sna.link == SnaLinkType::Ethernet ? sna.host_address : host; }
  /// Return the cause if this program cannot use a file, or an empty text.
  /// @param file      The file.
  /// @param features  The parts that the program has.
  static std::string problem(const IniFile& file, const ProgramFeatures& features = {});

  /// Return true if the session needs a password before it connects.
  bool wants_password() const { return type == SessionType::Display5250 && sign_on.needs_password(); }
  /// Use the device name of a printer session as the printer of a 5250
  /// display, if the display has no own name for it.
  /// @param printer  The profile of the printer session.
  void use_printer(const Profile& printer);
  /// Return the sizes that a 5250 display can have.
  static std::vector<ScreenSize> sizes5250();
  /// Return the largest number of positions on a screen.
  static int max_positions(SessionType type);
  /// The largest number of old rows that a VT display can keep.
  static constexpr int kMaxHistory = 100000;

  /// Return the options for a 3270 session.
  Session3270::Options options3270() const;
  /// Return the options for a 5250 session.
  Session5250::Options options5250() const;
  /// Return the options for a 3270 printer session.
  PrinterSession3270::Options options_printer3270() const;
  /// Return the options for a VT session.
  SessionVt::Options options_vt() const;
  /// Return the options for a 5250 printer session.
  PrinterSession5250::Options options_printer5250() const;
  /// Return the settings for the jobs of a host. The form of the page setup
  /// has priority.
  HostPrintOptions host_print_options() const;
  /// Make a session of the correct type.
  std::unique_ptr<Session> make_session() const;
};

/// A list of profiles that start together.
struct SessionGroup {
  std::vector<std::string> profiles;  ///< The paths of the files.

  /// Read a group file.
  static SessionGroup read(const IniFile& file);
  /// Return the file for the group.
  IniFile to_file() const;
};

}  // namespace openpcomm
