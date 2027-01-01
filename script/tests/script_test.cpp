// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the script objects with Lua.
#include "openpcomm/script.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>

#include "api_host.h"

using namespace openpcomm;
using namespace std::chrono_literals;
using namespace test;

namespace {

/// A program with one 3270 session that plays a script. The host sends the
/// next screen after each request.
struct TestHost : ScriptHost, ScriptSession, MacroPlayer::Owner {
  TestEmulator emulator;
  TestSession& session = emulator.add(TestSession::make_3270('A'));
  std::map<std::string, std::string> macros;
  std::vector<std::string> messages;
  std::chrono::milliseconds stop_after = 1h;
  bool files = true;
  std::uint64_t clients = 0;

  TestHost() { session.screens = {"f5 c3 11 40 40 1d 60 \"READY Ready\" 11 40 50 1d 48 13 11 40 5d 1d 60"}; }

  // The functions for all objects.
  std::optional<Bytes> call(const Bytes& request) override {
    return stopped() ? std::nullopt : std::optional(to_bytes(emulator.service.answer(*from_bytes<ApiRequest>(request), true)));
  }
  void sleep(std::chrono::milliseconds wait) override { emulator.sleep(wait); }
  Clock::time_point now() override { return emulator.now(); }
  bool stopped() override { return now().time_since_epoch() >= stop_after; }
  std::uint64_t new_client() override { return ++clients; }
  ScriptSession* own_session() override { return this; }
  bool permits_files() override { return files; }

  // The functions for the session of the script.
  char letter() const override { return 'A'; }
  bool with_session(const std::function<void(Session&)>& use) override {
    if (stopped()) {
      return false;
    }
    use(session.session());
    return true;
  }
  MacroPlayer::Owner& macro_owner() override { return *this; }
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
  CHECK_EQ(host.session.sent, bytes("7d c1 5d 11 40 c7 \"BOB\" 11 c1 d7 \"SECRET\" IAC EOR"));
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
                    "tostring(p.WaitForString('pass', 0, 0, 0, false, true)))\n"),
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
           "Line:1: This object has a session already.");
  // A script cannot read files or start programs.
  CHECK_EQ(host.run("MsgBox(tostring(io) .. tostring(os) .. tostring(require) .. tostring(load))"), "nilnilnilnil");
}

TEST(script_stops) {
  TestHost host;
  host.stop_after = 500ms;
  CHECK_EQ(host.run("autECLSession.autECLPS.WaitForString('NEVER')"), "The script stopped.");
  CHECK_EQ(host.run("while true do end"), "The script stopped.");
}

TEST(script_uses_other_sessions) {
  TestHost host;
  TestSession& other = host.emulator.add(TestSession::make_3270('B'));
  other.permit(false);
  CHECK_EQ(host.run("local list = CreateObject('PCOMM.autECLConnList')\n"
                    "MsgBox(list.Count .. list(2).Name .. list(2).Handle .. list.FindConnectionByName('a').ConnType)\n"
                    "MsgBox(tostring(list.FindConnectionByHandle(67)))\n"
                    "local p = CreateObject('pcomm.autECLPS')\n"
                    "p.SetConnectionByHandle(list(2).Handle)\n"
                    "p.SendKeys('BOB[tab]', 1, 8)\n"
                    "MsgBox(p.GetText(1, 8, 4) .. p.CursorPosRow)\n"
                    "MsgBox(autECLSession.autECLPS.GetText(1, 8, 3))"),
           "2B66DISP3270|nil|BOB 2|   ");
  CHECK_EQ(host.run("CreateObject('PCOMM.autECLPS').GetText()"), "Line:1: Select a session first.");
  CHECK_EQ(host.run("CreateObject('Word.Application')"), "Line:1: There is no class with the name Word.Application.");
  CHECK_EQ(host.run("CreateObject('PCOMM.autECLConnList')(3)"),
           "Line:1: There is no session with this number in the list.");
}

TEST(script_starts_sessions) {
  TestHost host;
  CHECK_EQ(host.run("local m = CreateObject('PCOMM.autECLConnMgr')\n"
                    "m.StartConnection('profile=a.ws connname=d')\n"
                    "m.autECLConnList.Refresh()\n"
                    "MsgBox(m.autECLConnList.Count)\n"
                    "m.StopConnection('D', 'saveprofile=no')\n"
                    "MsgBox(m.autECLConnList.Count)\n"
                    "m.autECLConnList.Refresh()\n"
                    "MsgBox(m.autECLConnList.Count)"),
           "2|2|1");
  CHECK_EQ(host.emulator.log.size(), 2u);
}

TEST(script_reads_fields) {
  TestHost host;
  CHECK_EQ(host.run("local f = autECLSession.autECLPS.autECLFieldList\n"
                    "MsgBox(f.Count)\n"
                    "f.Refresh(1)\n"
                    "local user = f.FindFieldByRowCol(1, 9)\n"
                    "MsgBox(user.StartRow .. ',' .. user.StartCol .. ',' .. user.EndCol .. ',' .. user.Length)\n"
                    "MsgBox(tostring(user.Protected) .. tostring(user.Display))\n"
                    "user.SetText('BOB')\n"
                    "MsgBox(user.GetText():sub(1, 4))\n"
                    "f.Refresh()\n"
                    "MsgBox(f.FindFieldByText('BOB').GetText():sub(1, 4))\n"
                    "MsgBox(f(1).GetText() .. tostring(f(1).Protected))\n"
                    "MsgBox(tostring(f.FindFieldByText('NONE')))"),
           "0|1,8,29,22|falsetrue|    |BOB |USER true|nil");
}

TEST(script_finds_screens) {
  TestHost host;
  CHECK_EQ(host.run("local d = CreateObject('PCOMM.autECLScreenDesc')\n"
                    "local r = CreateObject('PCOMM.autECLScreenReco')\n"
                    "local p = autECLSession.autECLPS\n"
                    "d.AddString('READY', 1, 2)\n"
                    "d.AddOIAInhibitStatus(1)\n"
                    "MsgBox(tostring(r.IsMatch(p, d)))\n"
                    "p.SendKeys('[enter]')\n"
                    "MsgBox(tostring(p.WaitForScreen(d, 1000)))\n"
                    "MsgBox(tostring(r.IsMatch(p, d)))\n"
                    "MsgBox(tostring(p.WaitWhileScreen(d, 100)))\n"
                    "r.AddPS(d)"),
           "Line:11: This object is not of the correct type.|false|true|true|false");
}

TEST(script_changes_the_window) {
  TestHost host;
  host.session.window_state = {.flags = ApiWindow::kVisible, .x = 10, .y = 20, .width = 300, .height = 200, .title = "Host"};
  CHECK_EQ(host.run("local w = autECLSession.autECLWinMetrics\n"
                    "MsgBox(w.WindowTitle .. w.Xpos .. tostring(w.Visible) .. tostring(w.Minimized))\n"
                    "MsgBox(table.concat({select(2, w.GetWindowRect())}, ','))\n"
                    "w.WindowTitle = 'New'\n"
                    "w.Ypos = 50"),
           "Host10truefalse|10,20,310,220");
  CHECK_EQ(host.session.names[ApiName::Window], "New");
  CHECK_EQ(host.session.window_state.flags, static_cast<int>(ApiWindow::kMove));
  CHECK_EQ(host.session.window_state.x, 10);
  CHECK_EQ(host.session.window_state.y, 50);
  CHECK_EQ(host.run("autECLSession.autECLWinMetrics.Minimized = true"), "");
  CHECK_EQ(host.session.window_state.flags, static_cast<int>(ApiWindow::kMinimized));
  CHECK_EQ(host.run("autECLSession.Name = 'B'"), "Line:1: A script cannot change Name.");
}

TEST(script_moves_files_only_with_permission) {
  TestHost host;
  host.session.transfer_state = {ApiProgress::State::Complete, 5, "TRANS03"};
  CHECK_EQ(host.run("MsgBox(autECLSession.autECLXfer.SendFile('C:\\\\A.TXT', 'A TEXT A', '(ASCII CRLF'))"), "3");
  host.files = false;
  host.session.transfer_command = "";
  CHECK_EQ(host.run("autECLSession.autECLXfer.ReceiveFile('C:\\\\A.TXT', 'A TEXT A', '')"),
           "Line:1: The user does not permit this script to use files.");
  CHECK_EQ(host.session.transfer_command, "");
}

TEST(object_events) {
  TestHost host;
  const auto use = [](ScriptObject& object, std::string_view name, std::vector<ScriptValue> arguments = {}) {
    ScriptCall call{std::move(arguments)};
    const ScriptResult result = object.members()[object.find(name).value()].use(object, call);
    CHECK_EQ(result.error, "");
    return result.value;
  };
  // Return the events as one text. The program does not pass on the key x.
  const auto events = [](ScriptObject& object) {
    std::string out;
    object.poll([&](ScriptEvent& event) {
      CHECK(std::ranges::count(object.events(), event.name, &ScriptEventType::name) == 1);
      out += std::string(event.name) + "(";
      for (std::size_t i = 0; i < event.call.arguments.size(); ++i) {
        out += event.call.text(i) + ",";
      }
      out += ")";
      if (event.name == "NotifyKeyEvent" && event.call.text(1) == "x") {
        event.call.arguments[2] = false;
      }
    });
    return out;
  };
  const auto space = make_script_object(host, "PCOMM.autECLPS"), manager = make_script_object(host, "autECLConnMgr");
  use(*space, "SetConnectionByName", {std::string("a")});
  CHECK_EQ(events(*space), "");
  use(*space, "RegisterPSEvent");
  use(*space, "RegisterKeyEvent");
  use(*manager, "RegisterStartEvent");
  for (const std::uint32_t key : {std::uint32_t{'x'}, std::uint32_t{'y'}, api_key(Key::Tab)}) {
    CHECK(host.emulator.service.take_key(host.session, key));
  }
  CHECK_EQ(events(*space), "NotifyKeyEvent(A,x,1,)NotifyKeyEvent(A,y,1,)NotifyKeyEvent(M,[tab],1,)");
  CHECK_EQ(std::get<std::string>(use(*space, "GetText", {1, 8, 3})), "y  ");
  host.emulator.sleep(20ms);
  CHECK_EQ(events(*space), "NotifyPSEvent()");
  use(*space, "UnregisterKeyEvent");
  CHECK_EQ(events(*space), "NotifyKeyStop(0,)");
  CHECK_EQ(events(*space), "");

  // The recognition of screens.
  const auto recognition = make_script_object(host, "autECLScreenReco"), screen = make_script_object(host, "autECLScreenDesc");
  use(*screen, "AddCursorPos", {1, 8});
  use(*recognition, "AddPS", {space});
  use(*recognition, "RegisterScreen", {screen});
  const auto count = [&] {
    int out = 0;
    recognition->poll([&](ScriptEvent& event) { out += event.name == "NotifyRecoEvent" && event.call.arguments[1] == ScriptValue(space); });
    return out;
  };
  CHECK_EQ(count(), 0);
  use(*space, "SetCursorPos", {1, 8});
  CHECK_EQ(count(), 1);
  CHECK_EQ(count(), 0);

  CHECK_EQ(events(*manager), "");
  host.emulator.add(TestSession::make_3270('C'));
  host.emulator.remove('A');
  CHECK_EQ(events(*manager), "NotifyStartEvent(67,1,)NotifyStartEvent(65,0,)");
  CHECK(events(*space).ends_with("NotifyPSStop(0,)"));
}

TEST(type_library_is_up_to_date) {
  // If this is not true, run script-idl and write its output to the file.
  std::ifstream file(OPENPCOMM_IDL);
  CHECK(make_idl() == std::string(std::istreambuf_iterator<char>(file), {}));
  CHECK_EQ(script_id("autECLConnList", ScriptId::Events), "{e36b1912-c2ac-41e5-ac5d-8d4d27b8bdff}");
}
