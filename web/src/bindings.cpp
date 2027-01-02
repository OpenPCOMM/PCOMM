// SPDX-License-Identifier: AGPL-3.0-only
// The functions and classes that JavaScript can use.
#include <emscripten/bind.h>

#include <string>

#include "openpcomm/codepage.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/profile.h"
#include "web_session.h"

namespace openpcomm {

namespace {

using emscripten::val;

/// Read the settings that the page can change.
/// @param text  The text of a `.ws` file.
/// @return An object with the settings.
val read_profile(const std::string& text) {
  const Profile profile = Profile::read(IniFile(text));
  val out = val::object();
  out.set("is5250", profile.type == SessionType::Display5250);
  out.set("host", profile.host);
  out.set("port", profile.port);
  out.set("names", profile.lu_names);
  out.set("rows", profile.screen_size.rows);
  out.set("columns", profile.screen_size.columns);
  out.set("codePage", profile.code_page);
  out.set("tn3270e", profile.tn3270e);
  out.set("user", profile.sign_on.user);
  out.set("wantsPassword", profile.wants_password());
  out.set("cursor", static_cast<int>(profile.appearance.cursor));
  out.set("cursorBlink", profile.appearance.cursor_blink);
  val colors = val::array();
  for (const std::uint32_t color : profile.appearance.colors) {
    colors.call<void>("push", color);
  }
  out.set("colors", colors);
  return out;
}

/// Write the settings that the form of the page has. All other lines stay.
/// @param text      The text of the `.ws` file before the change.
/// @param settings  An object with the same names as read_profile() gives.
/// @return The new text of the file.
std::string write_profile(const std::string& text, const val& settings) {
  IniFile file(text);
  Profile profile = Profile::read(file);
  profile.type = settings["is5250"].as<bool>() ? SessionType::Display5250 : SessionType::Display3270;
  profile.host = settings["host"].as<std::string>();
  profile.port = settings["port"].as<int>();
  profile.lu_names = settings["names"].as<std::string>();
  profile.screen_size = {settings["rows"].as<int>(), settings["columns"].as<int>()};
  profile.code_page = settings["codePage"].as<int>();
  profile.tn3270e = settings["tn3270e"].as<bool>();
  profile.sign_on.user = settings["user"].as<std::string>();
  profile.write(file);
  return file.text();
}

/// Return the cause if the program cannot use a file, or an empty text.
/// @param text  The text of a `.ws` file.
std::string profile_problem(const std::string& text) { return Profile::problem(IniFile(text), {.vt = false, .tls = false, .sna = false}); }

/// Return the numbers of the host code pages.
val code_pages() {
  val out = val::array();
  for (const int number : CodePage::numbers()) {
    out.call<void>("push", number);
  }
  return out;
}

}  // namespace

EMSCRIPTEN_BINDINGS(openpcomm) {
  using namespace emscripten;
  function("readProfile", &read_profile);
  function("writeProfile", &write_profile);
  function("profileProblem", &profile_problem);
  function("codePages", &code_pages);
  class_<WebSession>("WebSession")
      .constructor<const std::string&, val>()
      .function("connect", &WebSession::connect)
      .function("disconnect", &WebSession::disconnect)
      .function("run", &WebSession::run)
      .function("onOpen", &WebSession::on_open)
      .function("onData", &WebSession::on_data)
      .function("onClose", &WebSession::on_close)
      .function("key", &WebSession::key)
      .function("type", &WebSession::type)
      .function("mouse", &WebSession::mouse)
      .function("setPassword", &WebSession::set_password)
      .function("rows", &WebSession::rows)
      .function("columns", &WebSession::columns)
      .function("cursor", &WebSession::cursor)
      .function("takeAlarm", &WebSession::take_alarm)
      .function("update", &WebSession::update)
      .function("cells", &WebSession::cells)
      .function("graphics", &WebSession::graphics)
      .function("info", &WebSession::info);
}

}  // namespace openpcomm
