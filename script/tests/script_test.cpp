// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the script objects with Lua.
#include "openpcomm/script.h"

#include <deque>
#include <map>

#include "host_script.h"
#include "openpcomm/session3270.h"
#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;
using test::bytes;

namespace {

/// A program with one 3270 session and a host that sends the next screen after
/// each request.
struct TestHost : ScriptHost, MacroPlayer::Owner {
  Session3270 session{{}};
  std::deque<std::string> screens;
  Bytes sent;
  Clock::time_point time{};
  std::map<std::string, std::string> macros;
  std::vector<std::string> messages;
  std::chrono::milliseconds stop_after = 1h;

  TestHost() {
    session.connected({});
    session.receive(bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL "
                          "END-OF-RECORD IAC DO BINARY IAC WILL BINARY"),
                    {});
    session.take_output();
    show("f5 c3 11 40 40 1d 60 \"USER\" 11 40 c6 1d 40 13 11 40 5d 1d 60 11 c1 50 1d 60 \"PASS\" 11 c1 d6 1d 4c "
         "11 c1 5f 1d 60");
    screens = {"f5 c3 11 40 40 1d 60 \"READY Ready\" 11 40 50 1d 48 13 11 40 5d 1d 60"};
  }
  void show(const std::string& screen) { session.receive(bytes(screen + " IAC EOR"), {}); }

  bool with_session(const std::function<void(Session&)>& use) override {
    if (stopped()) {
      return false;
    }
    use(session);
    return true;
  }
  bool sleep(std::chrono::milliseconds wait) override {
    time += wait;
    if (const Bytes data = session.take_output(); !data.empty()) {
      sent.insert(sent.end(), data.begin(), data.end());
      if (!screens.empty()) {
        show(screens.front());
        screens.pop_front();
      }
    }
    return !stopped();
  }
  bool stopped() const override { return time.time_since_epoch() >= stop_after; }
  Clock::time_point now() const override { return time; }
  std::string session_name() const override { return "A"; }
  MacroPlayer::Owner& macro_owner() override { return *this; }
  bool set_connected(bool) override { return true; }
  void show_message(const std::string& text) override { messages.push_back(text); }
  std::optional<std::string> ask(const std::string&, bool hidden) override {
    return hidden ? std::optional<std::string>("SECRET") : std::nullopt;
  }

  std::optional<std::string> load_macro(const std::string& name) override {
    return macros.contains(name) ? std::optional(macros[name]) : std::nullopt;
  }
  void do_command(Command) override {}
  bool run_program(const std::string&) override { return true; }

  /// Run a script and return its messages with | between them, or the error.
  std::string run(const std::string& source) {
    messages.clear();
    const std::string error = run_lua({"LUA", "", source}, *this);
    std::string out = error;
    for (const std::string& message : messages) {
      out += (out.empty() ? "" : "|") + message;
    }
    return out;
  }
};

}  // namespace

TEST(script_files) {
  const Script script = Script::read(
      "[PCOMM SCRIPT HEADER]\r\nLANGUAGE=VBScript\r\nDESCRIPTION=Sign on\r\n[PCOMM SCRIPT SOURCE]\r\nOPTION EXPLICIT\r\nx=1\r\n");
  CHECK_EQ(script.language, "VBSCRIPT");
  CHECK_EQ(script.description, "Sign on");
  CHECK_EQ(script.source, "OPTION EXPLICIT\r\nx=1\r\n");
  CHECK_EQ(script.first_line, 5);
  CHECK_EQ(Script::read("[wait app]").language, "");
}

TEST(script_lines) {
  const Script lua{"LUA", "", ""}, vbs{"VBSCRIPT", "", ""};
  CHECK_EQ(lua.line_of(Key::Enter), "autECLSession.autECLPS.SendKeys(\"[enter]\")");
  CHECK_EQ(lua.line_of(TypeText{"a\"[\\\r"}), "autECLSession.autECLPS.SendKeys(\"a\\\"[[\\\\\\013\")");
  CHECK_EQ(vbs.line_of(TypeText{"a\"[\\\r"}), "autECLSession.autECLPS.SendKeys(\"a\"\"[[\\\" & Chr(13) & \"\")");
  CHECK_EQ(vbs.line_of(RunMacro{"logon"}), "autECLMacro(\"logon\")");
}

TEST(script_signs_on) {
  TestHost host;
  CHECK_EQ(host.run("local s = autECLSession\n"
                    "s.SetConnectionByName(ThisSessionName)\n"
                    "s.autECLOIA.WaitForAppAvailable()\n"
                    "MsgBox(tostring(s.autECLPS.WaitForAttrib(2, 7, \"0c\", \"3c\", 3, 10000)))\n"
                    "s.autECLPS.SendKeys(\"BOB[tab]SECRET[enter]\")\n"
                    "MsgBox(tostring(s.autECLPS:WaitForString(\"READY\", 1, 2, 10000, true)))\n"
                    "MsgBox(s.autECLPS.GetText(1, 2, 5) .. s.autECLPS.CursorPosRow .. \",\" .. s.autECLPS.cursorposcol)\n"),
           "true|true|READY1,18");
  CHECK_EQ(host.sent, bytes("7d c1 5d 11 40 c7 \"BOB\" 11 c1 d7 \"SECRET\" IAC EOR"));
}

TEST(script_screen_functions) {
  TestHost host;
  CHECK_EQ(host.run("local p = autECLSession.autECLPS\n"
                    "MsgBox(p.NumRows .. 'x' .. p.NumCols)\n"
                    "MsgBox(table.concat({tostring(p.SearchText('PASS'))}, ','))\n"
                    "local found, row, column = p.SearchText('PASS', 1, 1, 1)\n"
                    "MsgBox(row .. ',' .. column)\n"
                    "MsgBox(tostring(p.SearchText('USER', 2, 2, 1)))\n"
                    "MsgBox(tostring(p.SearchText('USER', 1, 2, 1)))\n"
                    "MsgBox(p.GetTextRect(1, 2, 2, 3))\n"
                    "p.SetText('BOB', 1, 8)\n"
                    "MsgBox(p.GetText(1, 2, 10))\n"
                    "p.SetCursorPos(2, 9)\n"
                    "MsgBox(tostring(p.WaitForCursor(2, 9, 0)) .. tostring(p.WaitWhileCursor(2, 9, 100)))\n"
                    "MsgBox(tostring(p.WaitForString('pass', 0, 0, 0, false, false)) .. "
                    "tostring(p.WaitForString('pass', 0, 0, 0)))\n"),
           "24x80|true|2,2|true|false|USPA|USER  BOB |truefalse|truefalse");
}

TEST(script_plays_macros) {
  TestHost host;
  host.macros["logon"] = "\"BOB\n[tab field]\n[input nd]\n[enter]\n[wait inp inh]";
  CHECK_EQ(host.run("autECLMacro('logon') MsgBox(autECLSession.autECLPS.GetText(1, 2, 5))"), "READY");
  CHECK_EQ(host.run("autECLSession.autECLPS.StartMacro('none')"), "Line:1: There is no macro with the name none.");
}

TEST(script_errors) {
  TestHost host;
  CHECK_EQ(host.run("\nx ="), "Line:2: unexpected symbol near <eof>");
  CHECK_EQ(host.run("autECLSession.Nothing()"), "Line:1: There is no member with the name Nothing.");
  CHECK_EQ(host.run("nothing()"), "Line:1: attempt to call a nil value (global 'nothing')");
  CHECK_EQ(host.run("autECLSession.autECLPS.SendKeys('[nokey]')"), "Line:1: There is no key with the name [nokey].");
  CHECK_EQ(host.run("autECLSession.autECLPS.SetCursorPos(25, 1)"), "Line:1: The place is not on the screen.");
  CHECK_EQ(host.run("autECLSession.SetConnectionByName('B')"),
           "Line:1: In this version, a script can use only its own session.");
  // A script cannot read files or start programs.
  CHECK_EQ(host.run("MsgBox(tostring(io) .. tostring(os) .. tostring(require) .. tostring(load))"), "nilnilnilnil");
}

TEST(script_stops) {
  TestHost host;
  host.stop_after = 500ms;
  CHECK_EQ(host.run("autECLSession.autECLPS.WaitForString('NEVER')"), "The script stopped.");
  CHECK_EQ(host.run("while true do end"), "The script stopped.");
}
