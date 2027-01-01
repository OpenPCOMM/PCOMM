// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/profile.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <optional>
#include <sstream>

namespace openpcomm {

namespace {

constexpr const char* kTelnet = "Telnet3270";
constexpr const char* kCommunication = "Communication";
constexpr const char* kDisplay = "3270";
constexpr const char* kOwn = "OpenPCOMM";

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

/// Read a screen size, for example 24x80.
ScreenSize read_size(const std::string& text) {
  const std::size_t x = text.find_first_of("xX");
  if (x == std::string::npos) {
    return {};
  }
  const ScreenSize size = {number(text, 24, 255, 0), number(text.substr(x + 1), 80, 255, 0)};
  return size.rows == 0 || size.columns == 0 || size.rows * size.columns > 16383 ? ScreenSize{} : size;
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
  return host == other.host && port == other.port && auto_connect == other.auto_connect &&
         auto_reconnect == other.auto_reconnect && keep_alive.method == other.keep_alive.method &&
         keep_alive.interval == other.keep_alive.interval && lu_names == other.lu_names &&
         screen_size == other.screen_size && code_page == other.code_page && tn3270e == other.tn3270e &&
         appearance == other.appearance;
}

std::string Profile::problem(const IniFile& file) {
  const std::string link = file.get(kCommunication, "Link", "telnet3270");
  const std::string session = file.get(kCommunication, "Session", "3270");
  if (link != "telnet3270") {
    return "This version connects only with Telnet to a 3270 host. The profile uses the link \"" + link + "\".";
  }
  if (session != "3270") {
    return "This version has only 3270 displays. The profile has a session of the type \"" + session + "\".";
  }
  if (flag(file.get(kTelnet, "Security", ""), false)) {
    return "The profile uses a secure connection (TLS). This version does not have TLS.";
  }
  return {};
}

Profile Profile::read(const IniFile& file) {
  Profile out;
  out.host = file.get(kTelnet, "HostName", "");
  out.port = number(file.get(kTelnet, "HostPortNumber", ""), 1, 65535, 23);
  out.lu_names = file.get(kTelnet, "LUName", "");
  out.auto_reconnect = flag(file.get(kTelnet, "AutoReconnect", ""), out.auto_reconnect);
  out.auto_connect = flag(file.get(kCommunication, "AutoConnect", ""), out.auto_connect);
  out.screen_size = read_size(file.get(kDisplay, "ScreenSize", ""));
  // The value can have a letter after the number, for example 037-U.
  out.code_page = number(file.get(kDisplay, "HostCodePage", ""), 1, 65535, 37);

  const auto own = [&](const std::string& key) { return file.get(kOwn, key, ""); };
  out.tn3270e = flag(own("TN3270E"), out.tn3270e);
  out.keep_alive.method = static_cast<KeepAlive::Method>(number(own("KeepAlive"), 0, 2, 0));
  out.keep_alive.interval = std::chrono::seconds(number(own("KeepAliveSeconds"), 5, 86400, 60));

  Appearance& look = out.appearance;
  look.font = file.get(kOwn, "Font", look.font);
  look.automatic_font = flag(own("AutomaticFont"), look.automatic_font);
  look.font_height = number(own("FontHeight"), 4, 200, look.font_height);
  look.cursor = static_cast<CursorShape>(number(own("Cursor"), 0, 2, 0));
  look.cursor_blink = flag(own("CursorBlink"), look.cursor_blink);
  look.rule_lines = static_cast<RuleLines>(number(own("RuleLines"), 0, 3, 0));
  look.toolbar = flag(own("Toolbar"), look.toolbar);
  look.status_bar = flag(own("StatusBar"), look.status_bar);
  for (int i = 0; i < kColorCount; ++i) {
    look.colors[i] = read_color(own(color_key(i)), look.colors[i]);
  }
  if (const auto place = number_list(own("Window")); place.size() == look.window.size()) {
    std::ranges::copy(place, look.window.begin());
  }
  return out;
}

void Profile::write(IniFile& file) const {
  const Profile old = read(file);
  // A value that did not change keeps its text. Thus the file stays correct
  // for the program that made it.
  const auto set = [&file](const char* section, const std::string& key, bool changed, const std::string& value) {
    if (changed) {
      file.set(section, key, value);
    }
  };
  if (!file.get("Profile", "ID")) {
    file.set("Profile", "ID", "WS");
    file.set("Profile", "Version", "9");
    file.set(kCommunication, "Link", "telnet3270");
    file.set(kCommunication, "Session", "3270");
  }
  set(kTelnet, "HostName", host != old.host, host);
  set(kTelnet, "HostPortNumber", port != old.port, std::to_string(port));
  set(kTelnet, "LUName", lu_names != old.lu_names, lu_names);
  set(kTelnet, "AutoReconnect", auto_reconnect != old.auto_reconnect, flag_text(auto_reconnect));
  set(kCommunication, "AutoConnect", auto_connect != old.auto_connect, flag_text(auto_connect));
  set(kDisplay, "ScreenSize", screen_size != old.screen_size, size_text(screen_size));
  char page[16];
  std::snprintf(page, sizeof page, "%03d", code_page);
  set(kDisplay, "HostCodePage", code_page != old.code_page, page);

  set(kOwn, "TN3270E", tn3270e != old.tn3270e, flag_text(tn3270e));
  set(kOwn, "KeepAlive", keep_alive.method != old.keep_alive.method,
      std::to_string(static_cast<int>(keep_alive.method)));
  set(kOwn, "KeepAliveSeconds", keep_alive.interval != old.keep_alive.interval,
      std::to_string(static_cast<long>(keep_alive.interval.count())));

  const Appearance& look = appearance;
  const Appearance& before = old.appearance;
  set(kOwn, "Font", look.font != before.font, look.font);
  set(kOwn, "AutomaticFont", look.automatic_font != before.automatic_font, flag_text(look.automatic_font));
  set(kOwn, "FontHeight", look.font_height != before.font_height, std::to_string(look.font_height));
  set(kOwn, "Cursor", look.cursor != before.cursor, std::to_string(static_cast<int>(look.cursor)));
  set(kOwn, "CursorBlink", look.cursor_blink != before.cursor_blink, flag_text(look.cursor_blink));
  set(kOwn, "RuleLines", look.rule_lines != before.rule_lines, std::to_string(static_cast<int>(look.rule_lines)));
  set(kOwn, "Toolbar", look.toolbar != before.toolbar, flag_text(look.toolbar));
  set(kOwn, "StatusBar", look.status_bar != before.status_bar, flag_text(look.status_bar));
  for (int i = 0; i < kColorCount; ++i) {
    char color[16];
    std::snprintf(color, sizeof color, "%06X", static_cast<unsigned>(look.colors[i]));
    set(kOwn, color_key(i), look.colors[i] != before.colors[i], color);
  }
  const auto& place = look.window;
  set(kOwn, "Window", place != before.window,
      std::to_string(place[0]) + "," + std::to_string(place[1]) + "," + std::to_string(place[2]) + "," +
          std::to_string(place[3]));
}

Session3270::Options Profile::session_options() const {
  Session3270::Options out;
  out.terminal.alternate = screen_size;
  if (const CodePage* page = CodePage::find(code_page)) {
    out.terminal.codepage = page;
  }
  out.tn3270e = tn3270e;
  std::string names = lu_names;
  std::ranges::replace(names, ',', ' ');
  std::istringstream in(names);
  for (std::string name; in >> name;) {
    out.lu_names.push_back(name);
  }
  return out;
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
