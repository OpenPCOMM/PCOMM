// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/profile.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <optional>
#include <sstream>
#include <tuple>

namespace openpcomm {

namespace {

constexpr const char* kCommunication = "Communication";
constexpr const char* kOwn = "OpenPCOMM";
constexpr const char* kEdit = "Edit";
constexpr const char* kKeyboard = "Keyboard";
constexpr const char* kKeypad = "Poppad";

/// The keys of the hotspots.
constexpr std::pair<const char*, bool HotspotSettings::*> kHotspotKeys[] = {
    {"HotspotShow", &HotspotSettings::show},     {"HotspotAddress", &HotspotSettings::url},
    {"HotspotKeys", &HotspotSettings::keys},     {"HotspotMacros", &HotspotSettings::macros},
    {"HotspotWords", &HotspotSettings::words},   {"HotspotEnter", &HotspotSettings::enter}};

/// The keys of the window settings that are on or off.
constexpr std::pair<const char*, bool Appearance::*> kWindowKeys[] = {
    {"AutomaticFont", &Appearance::automatic_font}, {"CursorBlink", &Appearance::cursor_blink},
    {"Toolbar", &Appearance::toolbar},              {"ResponseTime", &Appearance::response_time},
    {"StatusBar", &Appearance::status_bar},         {"MenuBar", &Appearance::menu_bar},
    {"Sound", &Appearance::sound},                  {"TitleLetter", &Appearance::title_letter},
    {"TitleSize", &Appearance::title_size},         {"TitleHost", &Appearance::title_host},
    {"FullScreen", &Appearance::full_screen},       {"FullScreenBars", &Appearance::full_screen_bars}};

/// The names in the file that are different for each type of session.
struct TypeNames {
  const char* link;     ///< The value of Link.
  const char* session;  ///< The value of Session and the section of the display.
  const char* telnet;   ///< The section of the connection.
  const char* device;   ///< The key of the device names.
};

/// Return the names for a type of session.
const TypeNames& names_of(SessionType type) {
  static constexpr TypeNames k3270 = {"telnet3270", "3270", "Telnet3270", "LUName"};
  static constexpr TypeNames k5250 = {"telnet5250", "5250", "Telnet5250", "WorkStationID"};
  // The public documents do not give the names for a VT display, thus these
  // names are our own.
  static constexpr TypeNames kVt = {"telnetvt", "VT", "TelnetVT", "DeviceName"};
  // A printer session has the names of the display for the same host.
  switch (type) {
    case SessionType::Display5250:
    case SessionType::Printer5250: return k5250;
    case SessionType::DisplayVt: return kVt;
    default: return k3270;
  }
}

// The key for the type of session in our section. The public documents do not
// tell how other programs mark a printer session.
constexpr const char* kSessionType = "SessionType";

/// Read the type of session from a file.
SessionType type_of(const IniFile& file) {
  const std::string name = file.get(kCommunication, "Session", "");
  if (file.get(kOwn, kSessionType, "") == "Printer") {
    return name == names_of(SessionType::Printer5250).session ? SessionType::Printer5250 : SessionType::Printer3270;
  }
  for (const SessionType type : {SessionType::Display5250, SessionType::DisplayVt}) {
    if (name == names_of(type).session) {
      return type;
    }
  }
  return SessionType::Display3270;
}

/// Divide a list of names.
std::vector<std::string> split_names(std::string names) {
  std::ranges::replace(names, ',', ' ');
  std::istringstream in(names);
  std::vector<std::string> out;
  for (std::string name; in >> name;) {
    out.push_back(name);
  }
  return out;
}

/// Read a number at the start of a text.
/// @param text      The text.
/// @param low       The smallest correct number.
/// @param high      The largest correct number.
/// @param fallback  The result if the text has no correct number.
int number(const std::string& text, int low, int high, int fallback) {
  int value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  return result.ec == std::errc{} && value >= low && value <= high ? value : fallback;
}

/// Read a Y or N value.
bool flag(const std::string& text, bool fallback) {
  return text.empty() ? fallback : text[0] == 'Y' || text[0] == 'y' || text[0] == '1';
}

std::string flag_text(bool value) { return value ? "Y" : "N"; }

/// Read a list of numbers with commas between them.
std::vector<int> number_list(const std::string& text) {
  std::vector<int> out;
  std::istringstream in(text);
  for (std::string item; std::getline(in, item, ',');) {
    out.push_back(number(item, -100000, 100000, 0));
  }
  return out;
}

std::string size_text(ScreenSize size) { return std::to_string(size.rows) + "x" + std::to_string(size.columns); }

/// The names of the sets of characters, in the order of VtEncoding.
constexpr const char* kEncodings[] = {"ASCII", "DEC", "ISO8859-1", "ISO8859-15", "UTF-8"};

/// Read the name of a set of characters.
VtEncoding read_encoding(const std::string& text, VtEncoding fallback) {
  const auto found = std::ranges::find(kEncodings, text);
  return found == std::end(kEncodings) ? fallback : static_cast<VtEncoding>(found - std::begin(kEncodings));
}

/// The names of the methods for the automatic sign-on, in the order of
/// SignOn::Method.
constexpr const char* kSignOnMethods[] = {"DES", "SHA", "KERBEROS"};

/// Read the name of a method for the automatic sign-on.
SignOn::Method read_method(const std::string& text) {
  const auto found = std::ranges::find(kSignOnMethods, text);
  return found == std::end(kSignOnMethods) ? SignOn::Method::Sha1
                                           : static_cast<SignOn::Method>(found - std::begin(kSignOnMethods));
}

/// Read a screen size, for example 24x80.
/// @param text  The text.
/// @param max   The largest number of positions.
ScreenSize read_size(const std::string& text, int max) {
  const std::size_t x = text.find_first_of("xX");
  if (x == std::string::npos) {
    return {};
  }
  const ScreenSize size = {number(text, 24, 255, 0), number(text.substr(x + 1), 80, 255, 0)};
  return size.rows == 0 || size.columns == 0 || size.rows * size.columns > max ? ScreenSize{} : size;
}

/// Read a color, for example 00FF00.
std::uint32_t read_color(const std::string& text, std::uint32_t fallback) {
  std::uint32_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 16);
  return result.ec == std::errc{} && value <= 0xffffff ? value : fallback;
}

std::string color_key(int index) { return "Color" + std::to_string(index); }

}  // namespace

Appearance::Colors Appearance::default_colors() {
  return {
      0x000000, 0x7890f0, 0xf01818, 0xf078f8, 0x24d830, 0x58f0f0, 0xf0f018, 0xffffff,  // X'F0' to X'F7'
      0x101010, 0x3050d0, 0xf08a00, 0x9060e0, 0x90ee90, 0xa0eeee, 0xa0a0a0, 0xffffff,  // X'F8' to X'FF'
      0x24d830, 0xf01818, 0x7890f0, 0xffffff,  // Fields without a color from the host.
  };
}

bool Profile::operator==(const Profile& other) const {
  const auto sign_on_of = [](const Profile& profile) {
    const SignOn& item = profile.sign_on;
    return std::tie(item.user, item.method, item.current_library, item.initial_menu, item.initial_program);
  };
  return type == other.type && associated_printer == other.associated_printer && enhanced == other.enhanced &&
         sign_on_of(*this) == sign_on_of(other) && host == other.host && port == other.port && auto_connect == other.auto_connect &&
         auto_reconnect == other.auto_reconnect && keep_alive.method == other.keep_alive.method &&
         keep_alive.interval == other.keep_alive.interval && tls == other.tls &&
         sna == other.sna && express_application == other.express_application && lu_names == other.lu_names &&
         screen_size == other.screen_size && code_page == other.code_page && tn3270e == other.tn3270e &&
         host_graphics == other.host_graphics &&
         vt == other.vt && appearance == other.appearance && keyboard == other.keyboard && edit == other.edit &&
         pointer == other.pointer && print == other.print && transfer == other.transfer && ftp == other.ftp &&
         host_print == other.host_print && printer_device == other.printer_device &&
         printer_link == other.printer_link && start_macro == other.start_macro &&
         permits_programs == other.permits_programs && save_on_exit == other.save_on_exit;
}

std::string Profile::problem(const IniFile& file, const ProgramFeatures& features) {
  const std::string link = file.get(kCommunication, "Link", "telnet3270");
  const std::string session = file.get(kCommunication, "Session", "3270");
  const TypeNames& names = names_of(type_of(file));
  if (session != names.session) {
    return "This version has only 3270, 5250 and VT sessions. The profile has a session of the type \"" + session + "\".";
  }
  const SnaSettings sna = SnaSettings::read(file, kOwn, link);
  const bool has_sna = sna.active() && type_of(file) != SessionType::DisplayVt;
  if (has_sna && !features.sna) {
    return "The profile uses an SNA connection. This program does not have SNA. The Windows program has it.";
  }
  if (has_sna && sna.uses_peer() &&
      !(SnaSettings::is_complete_name(sna.name) && SnaSettings::is_complete_name(sna.host_name))) {
    return "The connection uses LU 6.2, and the SNA names of the two nodes are not complete.";
  }
  if (link != names.link && !has_sna) {
    return "This version does not have the type of link \"" + link + "\" for a " + session + " session.";
  }
  if (!features.printer && is_printer(type_of(file))) {
    return "This program does not have printer sessions. The Windows program has them.";
  }
  if (!features.vt && type_of(file) == SessionType::DisplayVt) {
    return "This program does not have a VT display. The Windows program has it.";
  }
  if (!features.tls && flag(file.get(names.telnet, "Security", ""), false)) {
    return "The profile uses a secure connection (TLS). This program does not have TLS. The Windows program has it.";
  }
  return {};
}

Profile Profile::read(const IniFile& file) {
  Profile out;
  out.type = type_of(file);
  const TypeNames& names = names_of(out.type);
  out.host = file.get(names.telnet, "HostName", "");
  out.port = number(file.get(names.telnet, "HostPortNumber", ""), 1, 65535, 23);
  if (out.type != SessionType::DisplayVt) {
    out.sna = SnaSettings::read(file, kOwn, file.get(kCommunication, "Link", ""));
  }
  // The name of a 5250 device can also be in the section of the display.
  out.lu_names = file.get(names.telnet, names.device, file.get(names.session, names.device, ""));
  out.auto_reconnect = flag(file.get(names.telnet, "AutoReconnect", ""), out.auto_reconnect);
  out.auto_connect = flag(file.get(kCommunication, "AutoConnect", ""), out.auto_connect);
  out.screen_size = read_size(file.get(names.session, "ScreenSize", ""), max_positions(out.type));
  if (out.type == SessionType::Display5250 && std::ranges::count(sizes5250(), out.screen_size) == 0) {
    out.screen_size = {};
  }
  // The value can have a letter after the number, for example 037-U.
  out.code_page = number(file.get(names.session, "HostCodePage", ""), 1, 65535, 37);

  const auto own = [&](const std::string& key) { return file.get(kOwn, key, ""); };
  out.tn3270e = flag(own("TN3270E"), out.tn3270e);
  out.host_graphics = flag(own("HostGraphics"), out.host_graphics);
  out.express_application = own("ExpressLogon");
  out.start_macro = own("StartMacro");
  out.permits_programs = flag(own("PermitPrograms"), true);
  out.save_on_exit = flag(own("SaveOnExit"), false);
  out.associated_printer = own("AssociatedPrinter");
  out.printer_link = {own("PrinterSession"), flag(own("PrinterSessionCloses"), true)};
  if (flag(file.get(names.telnet, "Security", ""), false)) {
    out.tls.start = own("TLSStart") == "Telnet" ? TlsStart::Telnet : TlsStart::Immediate;
  }
  out.tls.trusted_certificate = own("TLSTrust");
  out.tls.issuer_file = own("TLSIssuerFile");
  out.tls.client_certificate = own("TLSCertificate");
  out.tls.old_versions = flag(own("TLSOldVersions"), out.tls.old_versions);
  out.enhanced = flag(own("Enhanced5250"), out.enhanced);
  out.sign_on.user = own("SignOnUser");
  out.sign_on.method = read_method(own("SignOnMethod"));
  out.sign_on.current_library = own("SignOnLibrary");
  out.sign_on.initial_menu = own("SignOnMenu");
  out.sign_on.initial_program = own("SignOnProgram");
  out.vt.terminal.machine = VtMachine::find(own("VTMachine")).name;
  out.vt.terminal.encoding = read_encoding(own("VTCharacterSet"), out.vt.terminal.encoding);
  out.vt.terminal.history = number(own("VTHistory"), 0, kMaxHistory, out.vt.terminal.history);
  out.vt.terminal.answerback = own("VTAnswerback");
  out.vt.terminal.bitmap_font = flag(own("VTBitmapFont"), out.vt.terminal.bitmap_font);
  out.vt.terminal.local_editing = flag(own("VTLocalEditing"), out.vt.terminal.local_editing);
  out.vt.host_printing = flag(own("VTHostPrinting"), out.vt.host_printing);
  out.vt.backspace_is_delete = flag(own("VTBackspaceDelete"), out.vt.backspace_is_delete);
  out.keep_alive.method = static_cast<KeepAlive::Method>(number(own("KeepAlive"), 0, 2, 0));
  out.keep_alive.interval = std::chrono::seconds(number(own("KeepAliveSeconds"), 5, 86400, 60));

  out.print = PrintSettings::read(file, kOwn);
  out.transfer = TransferSettings::read(file);
  out.ftp = FtpSettings::read(file);
  out.host_print = read_host_print(file);
  out.printer_device = read_printer_device(file);

  Appearance& look = out.appearance;
  look.font = file.get(kOwn, "Font", look.font);
  for (const auto& [key, value] : kWindowKeys) {
    look.*value = flag(own(key), look.*value);
  }
  look.font_height = number(own("FontHeight"), 4, 200, look.font_height);
  look.cursor = static_cast<CursorShape>(number(own("Cursor"), 0, 2, 0));
  look.rule_lines = static_cast<RuleLines>(number(own("RuleLines"), 0, 3, 0));
  look.title = own("Title");
  look.icon_file = own("IconFile");
  look.toolbar_file = own("ToolbarFile");
  look.toolbar_style = static_cast<ToolbarStyle>(number(own("ToolbarStyle"), 0, 2, 0));
  for (int i = 0; i < kColorCount; ++i) {
    look.colors[i] = read_color(own(color_key(i)), look.colors[i]);
  }
  if (const auto place = number_list(own("Window")); place.size() == look.window.size()) {
    std::ranges::copy(place, look.window.begin());
  }

  if (flag(file.get(kKeyboard, "IBMDefaultKeyboard", ""), false)) {
    out.keyboard.layout = KeyboardLayout::Classic;
  } else {
    out.keyboard.layout = flag(own("CombinedKeyboard"), false) ? KeyboardLayout::Combined : KeyboardLayout::Standard;
    out.keyboard.file = file.get(kKeyboard, "DefaultKeyboard", "");
  }

  PointerSettings& pointer = out.pointer;
  pointer.keypad_file = file.get(kKeypad, "DefaultPoppad", "");
  pointer.mouse_file = own("MouseFile");
  pointer.light_pen = flag(own("LightPen"), pointer.light_pen);
  for (const auto& [key, value] : kHotspotKeys) {
    pointer.hotspots.*value = flag(own(key), pointer.hotspots.*value);
  }

  EditSettings& edit = out.edit;
  const auto edit_flag = [&file](const char* key, bool value) { return flag(file.get(kEdit, key, ""), value); };
  edit.only_marked = flag(own("CopyOnlyMarked"), edit.only_marked);
  edit.keep_mark = edit_flag("TrimRectRemainAfterEdit", edit.keep_mark);
  edit.auto_copy = edit_flag("AutoCopy", edit.auto_copy);
  edit.paste.flow = flag(own("PasteInFields"), false) ? PasteRules::Flow::Fields : PasteRules::Flow::Rows;
  edit.paste.stop_at_protected = flag(own("PasteStopsAtProtected"), edit.paste.stop_at_protected);
  edit.paste.wrap = flag(own("PasteWrapsLines"), edit.paste.wrap);
  edit.table.split = edit_flag("Sylk", true) && edit_flag("Biff3", true);
  edit.table.skip_rules = edit_flag("MaskGridCharacter", edit.table.skip_rules);
  edit.table.numbers = edit_flag("ConvertToNumeric", edit.table.numbers);
  return out;
}

void Profile::write(IniFile& file) const {
  // The sections of the other type stay in the file, but have no function.
  const TypeNames& names = names_of(type);
  if (!file.get("Profile", "ID")) {
    file.set("Profile", "ID", "WS");
    file.set("Profile", "Version", "9");
  }
  if (!file.get(kCommunication, "Session") || type_of(file) != type) {
    file.set(kCommunication, "Link", names.link);
    file.set(kCommunication, "Session", names.session);
    if (is_printer(type) || is_printer(type_of(file))) {
      file.set(kOwn, kSessionType, is_printer(type) ? "Printer" : "Display");
    }
  }
  const Profile old = read(file);
  if (sna.link != old.sna.link) {
    file.set(kCommunication, "Link", sna.active() ? sna.link_name() : names.link);
  }
  sna.write(file, kOwn, old.sna);
  // A value that did not change keeps its text. Thus the file stays correct
  // for the program that made it.
  const auto set = [&file](const char* section, const std::string& key, bool changed, const std::string& value) {
    if (changed) {
      file.set(section, key, value);
    }
  };
  set(names.telnet, "HostName", host != old.host, host);
  set(names.telnet, "HostPortNumber", port != old.port, std::to_string(port));
  set(names.telnet, names.device, lu_names != old.lu_names, lu_names);
  set(names.telnet, "AutoReconnect", auto_reconnect != old.auto_reconnect, flag_text(auto_reconnect));
  set(kCommunication, "AutoConnect", auto_connect != old.auto_connect, flag_text(auto_connect));
  set(names.session, "ScreenSize", screen_size != old.screen_size, size_text(screen_size));
  char page[16];
  std::snprintf(page, sizeof page, "%03d", code_page);
  set(names.session, "HostCodePage", code_page != old.code_page, page);

  set(kOwn, "TN3270E", tn3270e != old.tn3270e, flag_text(tn3270e));
  set(kOwn, "HostGraphics", host_graphics != old.host_graphics, flag_text(host_graphics));
  set(kOwn, "ExpressLogon", express_application != old.express_application, express_application);
  set(kOwn, "StartMacro", start_macro != old.start_macro, start_macro);
  set(kOwn, "PermitPrograms", permits_programs != old.permits_programs, flag_text(permits_programs));
  set(kOwn, "SaveOnExit", save_on_exit != old.save_on_exit, flag_text(save_on_exit));
  set(names.telnet, "Security", tls.secure() != old.tls.secure(), flag_text(tls.secure()));
  set(kOwn, "TLSStart", tls.secure() && tls.start != old.tls.start,
      tls.start == TlsStart::Telnet ? "Telnet" : "Connect");
  set(kOwn, "TLSTrust", tls.trusted_certificate != old.tls.trusted_certificate, tls.trusted_certificate);
  set(kOwn, "TLSIssuerFile", tls.issuer_file != old.tls.issuer_file, tls.issuer_file);
  set(kOwn, "TLSCertificate", tls.client_certificate != old.tls.client_certificate, tls.client_certificate);
  set(kOwn, "TLSOldVersions", tls.old_versions != old.tls.old_versions, flag_text(tls.old_versions));
  set(kOwn, "AssociatedPrinter", associated_printer != old.associated_printer, associated_printer);
  set(kOwn, "PrinterSession", printer_link.file != old.printer_link.file, printer_link.file);
  set(kOwn, "PrinterSessionCloses", printer_link.close != old.printer_link.close, flag_text(printer_link.close));
  set(kOwn, "Enhanced5250", enhanced != old.enhanced, flag_text(enhanced));
  set(kOwn, "SignOnUser", sign_on.user != old.sign_on.user, sign_on.user);
  set(kOwn, "SignOnMethod", sign_on.method != old.sign_on.method,
      kSignOnMethods[static_cast<int>(sign_on.method)]);
  set(kOwn, "SignOnLibrary", sign_on.current_library != old.sign_on.current_library, sign_on.current_library);
  set(kOwn, "SignOnMenu", sign_on.initial_menu != old.sign_on.initial_menu, sign_on.initial_menu);
  set(kOwn, "SignOnProgram", sign_on.initial_program != old.sign_on.initial_program, sign_on.initial_program);
  const ScreenVt::Options &terminal = vt.terminal, &old_terminal = old.vt.terminal;
  set(kOwn, "VTMachine", terminal.machine != old_terminal.machine, terminal.machine);
  set(kOwn, "VTCharacterSet", terminal.encoding != old_terminal.encoding,
      kEncodings[static_cast<int>(terminal.encoding)]);
  set(kOwn, "VTHistory", terminal.history != old_terminal.history, std::to_string(terminal.history));
  set(kOwn, "VTAnswerback", terminal.answerback != old_terminal.answerback, terminal.answerback);
  set(kOwn, "VTBitmapFont", terminal.bitmap_font != old_terminal.bitmap_font, flag_text(terminal.bitmap_font));
  set(kOwn, "VTLocalEditing", terminal.local_editing != old_terminal.local_editing, flag_text(terminal.local_editing));
  set(kOwn, "VTHostPrinting", vt.host_printing != old.vt.host_printing, flag_text(vt.host_printing));
  set(kOwn, "VTBackspaceDelete", vt.backspace_is_delete != old.vt.backspace_is_delete,
      flag_text(vt.backspace_is_delete));
  set(kOwn, "KeepAlive", keep_alive.method != old.keep_alive.method,
      std::to_string(static_cast<int>(keep_alive.method)));
  set(kOwn, "KeepAliveSeconds", keep_alive.interval != old.keep_alive.interval,
      std::to_string(static_cast<long>(keep_alive.interval.count())));

  print.write(file, kOwn);
  write_host_print(host_print, file);
  transfer.write(file);
  ftp.write(file);
  write_printer_device(printer_device, file);

  const Appearance& look = appearance;
  const Appearance& before = old.appearance;
  set(kOwn, "Font", look.font != before.font, look.font);
  for (const auto& [key, value] : kWindowKeys) {
    set(kOwn, key, look.*value != before.*value, flag_text(look.*value));
  }
  set(kOwn, "Title", look.title != before.title, look.title);
  set(kOwn, "IconFile", look.icon_file != before.icon_file, look.icon_file);
  set(kOwn, "FontHeight", look.font_height != before.font_height, std::to_string(look.font_height));
  set(kOwn, "Cursor", look.cursor != before.cursor, std::to_string(static_cast<int>(look.cursor)));
  set(kOwn, "RuleLines", look.rule_lines != before.rule_lines, std::to_string(static_cast<int>(look.rule_lines)));
  set(kOwn, "ToolbarFile", look.toolbar_file != before.toolbar_file, look.toolbar_file);
  set(kOwn, "ToolbarStyle", look.toolbar_style != before.toolbar_style,
      std::to_string(static_cast<int>(look.toolbar_style)));
  for (int i = 0; i < kColorCount; ++i) {
    char color[16];
    std::snprintf(color, sizeof color, "%06X", static_cast<unsigned>(look.colors[i]));
    set(kOwn, color_key(i), look.colors[i] != before.colors[i], color);
  }
  const auto& place = look.window;
  set(kOwn, "Window", place != before.window,
      std::to_string(place[0]) + "," + std::to_string(place[1]) + "," + std::to_string(place[2]) + "," +
          std::to_string(place[3]));

  const bool classic = keyboard.layout == KeyboardLayout::Classic && keyboard.file.empty();
  const bool was_classic = old.keyboard.layout == KeyboardLayout::Classic;
  const bool combined = keyboard.layout == KeyboardLayout::Combined;
  set(kKeyboard, "IBMDefaultKeyboard", classic != was_classic, flag_text(classic));
  set(kKeyboard, "DefaultKeyboard", keyboard.file != file.get(kKeyboard, "DefaultKeyboard", "") && !classic,
      keyboard.file);
  set(kOwn, "CombinedKeyboard", combined != flag(file.get(kOwn, "CombinedKeyboard", ""), false), flag_text(combined));

  set(kKeypad, "DefaultPoppad", pointer.keypad_file != old.pointer.keypad_file, pointer.keypad_file);
  set(kOwn, "MouseFile", pointer.mouse_file != old.pointer.mouse_file, pointer.mouse_file);
  set(kOwn, "LightPen", pointer.light_pen != old.pointer.light_pen, flag_text(pointer.light_pen));
  for (const auto& [key, value] : kHotspotKeys) {
    set(kOwn, key, pointer.hotspots.*value != old.pointer.hotspots.*value, flag_text(pointer.hotspots.*value));
  }

  const EditSettings& last = old.edit;
  set(kOwn, "CopyOnlyMarked", edit.only_marked != last.only_marked, flag_text(edit.only_marked));
  set(kEdit, "TrimRectRemainAfterEdit", edit.keep_mark != last.keep_mark, flag_text(edit.keep_mark));
  set(kEdit, "AutoCopy", edit.auto_copy != last.auto_copy, flag_text(edit.auto_copy));
  set(kOwn, "PasteInFields", edit.paste.flow != last.paste.flow,
      flag_text(edit.paste.flow == PasteRules::Flow::Fields));
  set(kOwn, "PasteStopsAtProtected", edit.paste.stop_at_protected != last.paste.stop_at_protected,
      flag_text(edit.paste.stop_at_protected));
  set(kOwn, "PasteWrapsLines", edit.paste.wrap != last.paste.wrap, flag_text(edit.paste.wrap));
  for (const char* format : {"Sylk", "Biff3"}) {
    set(kEdit, format, edit.table.split != last.table.split, flag_text(edit.table.split));
  }
  set(kEdit, "MaskGridCharacter", edit.table.skip_rules != last.table.skip_rules, flag_text(edit.table.skip_rules));
  set(kEdit, "ConvertToNumeric", edit.table.numbers != last.table.numbers, flag_text(edit.table.numbers));
}

std::vector<ScreenSize> Profile::sizes5250() { return {{24, 80}, {27, 132}}; }

int Profile::max_positions(SessionType type) {
  // A 3270 display has no addresses for more positions.
  return type == SessionType::DisplayVt ? 255 * 255 : 16383;
}

Session3270::Options Profile::options3270() const {
  Session3270::Options out;
  out.terminal.alternate = screen_size;
  out.terminal.graphics = host_graphics;
  if (const CodePage* page = CodePage::find(code_page)) {
    out.terminal.codepage = page;
  }
  out.tn3270e = tn3270e;
  out.express_application = express_application;
  out.lu_names = split_names(lu_names);
  if (sna.active()) {
    // The address selects the unit, and TN3270E carries its sessions.
    out.tn3270e = true;
    out.express_application.clear();
    out.lu_names.clear();
  }
  return out;
}

Session5250::Options Profile::options5250() const {
  Session5250::Options out;
  out.terminal.model = *Model5250::find(screen_size.columns == 132 ? "3477-FC" : "3179-2");
  if (const CodePage* page = CodePage::find(code_page)) {
    out.terminal.codepage = page;
    if (page->double_byte() != nullptr) {
      out.terminal.model = *Model5250::find("5555-C01");
    }
  }
  out.terminal.model.enhanced = enhanced;
  out.connection.device_names = split_names(lu_names);
  out.connection.associated_printer = associated_printer;
  if (sign_on.active() && !sna.active()) {
    out.connection.sign_on = sign_on;
  }
  return out;
}

HostPrintOptions Profile::host_print_options() const {
  HostPrintOptions out = host_print;
  const auto use = [](int& value, int page_value) { value = page_value > 0 ? page_value : value; };
  use(out.columns, print.page.columns);
  use(out.lines, print.page.lines);
  use(out.characters_per_inch, print.page.characters_per_inch);
  use(out.lines_per_inch, print.page.lines_per_inch);
  return out;
}

PrinterSession3270::Options Profile::options_printer3270() const {
  PrinterSession3270::Options out;
  out.printer.print = host_print_options();
  if (const CodePage* page = CodePage::find(code_page)) {
    out.printer.codepage = page;
  }
  out.connection.tn3270e = tn3270e;
  out.connection.lu_names = split_names(lu_names);
  if (sna.active()) {
    out.connection.tn3270e = true;
    out.connection.lu_names.clear();
  } else if (out.connection.lu_names.empty()) {
    out.connection.display_lu = display_lu;
  }
  return out;
}

void Profile::use_printer(const Profile& printer) {
  const auto names = split_names(printer.lu_names);
  // The character = is a place for a number. The full name is not known.
  if (type == SessionType::Display5250 && printer.type == SessionType::Printer5250 && associated_printer.empty() &&
      !names.empty() && names[0].find('=') == std::string::npos) {
    associated_printer = names[0];
  }
}

PrinterSession5250::Options Profile::options_printer5250() const {
  PrinterSession5250::Options out;
  out.printer.print = host_print_options();
  if (const CodePage* page = CodePage::find(code_page)) {
    out.printer.codepage = page;
  }
  out.connection.device_names = split_names(lu_names);
  out.connection.code_page = code_page;
  out.connection.printer = used_printer_device(printer_device);
  return out;
}

SessionVt::Options Profile::options_vt() const {
  SessionVt::Options out = vt;
  out.terminal.size = screen_size;
  return out;
}

std::unique_ptr<Session> Profile::make_session() const {
  switch (type) {
    case SessionType::Display5250: return std::make_unique<Session5250>(options5250());
    case SessionType::DisplayVt: return std::make_unique<SessionVt>(options_vt());
    case SessionType::Printer3270: return std::make_unique<PrinterSession3270>(options_printer3270());
    case SessionType::Printer5250: return std::make_unique<PrinterSession5250>(options_printer5250());
    default: return std::make_unique<Session3270>(options3270());
  }
}

SessionGroup SessionGroup::read(const IniFile& file) {
  SessionGroup out;
  for (int i = 1;; ++i) {
    const auto path = file.get("Group", "Session" + std::to_string(i));
    if (!path) {
      return out;
    }
    out.profiles.push_back(*path);
  }
}

IniFile SessionGroup::to_file() const {
  IniFile out;
  for (std::size_t i = 0; i < profiles.size(); ++i) {
    out.set("Group", "Session" + std::to_string(i + 1), profiles[i]);
  }
  return out;
}

}  // namespace openpcomm
