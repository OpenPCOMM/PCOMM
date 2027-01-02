// SPDX-License-Identifier: AGPL-3.0-only
// Tests of macro files, of the player and of the recorder.
#include "openpcomm/macro.h"

#include <map>

#include "host_script.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"
#include "openpcomm/session_vt.h"
#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;
using test::bytes;

namespace {

constexpr Session::Clock::time_point kStart{};

/// A program with macros in memory.
struct TestOwner : MacroPlayer::Owner {
  std::map<std::string, std::string> files;
  std::vector<Command> commands;
  std::vector<std::string> programs;

  std::optional<std::string> load_macro(const std::string& name) override {
    const auto found = files.find(name);
    return found == files.end() ? std::nullopt : std::optional(found->second);
  }
  void do_command(Command command) override { commands.push_back(command); }
  bool run_program(const std::string& command) override {
    programs.push_back(command);
    return command != "missing";
  }
};

/// A session and a player.
struct Stage {
  TestOwner owner;
  MacroPlayer player{owner};
  Session& session;
  Session::Clock::time_point now = kStart;

  explicit Stage(Session& used) : session(used) {}
  /// Start the macro "main".
  bool start(const std::string& text) {
    owner.files["main"] = text;
    return player.start("main", session);
  }
  /// Play after a time and return the bytes for the host.
  Bytes run(std::chrono::milliseconds time = 0ms) {
    now += time;
    player.run(session, now);
    return session.take_output();
  }
};

/// Give bytes from the host to a session.
void host(Session& session, const std::string& data) { session.receive(bytes(data), kStart); }

/// Type characters as the user does.
void type(Session& session, std::string_view text) {
  for (const char c : text) {
    session.type(static_cast<char32_t>(c));
  }
}

/// Return the first wait step of a macro with one line.
WaitStep wait_step(const std::string& line) {
  const Macro macro = Macro::read(line, false);
  CHECK_EQ(macro.error(), "");
  return macro.steps().empty() ? WaitStep{} : std::get<WaitStep>(macro.steps().front().what);
}

// A 3270 logon screen: the user field at row 1, column 8, and the password
// field, which does not show its characters, at row 2, column 8.
constexpr const char* kNegotiation3270 =
    "IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD IAC DO BINARY "
    "IAC WILL BINARY";
constexpr const char* kLogon3270 =
    "f5 c3 11 40 40 1d 60 \"USER\" 11 40 c6 1d 40 13 11 40 5d 1d 60 11 c1 50 1d 60 \"PASS\" 11 c1 d6 1d 4c "
    "11 c1 5f 1d 60 IAC EOR";
constexpr const char* kReady3270 = "f5 c3 11 40 40 1d 60 \"READY\" 11 40 c7 1d 40 13 IAC EOR";

/// Start a 3270 session.
void connect3270(Session& session) {
  session.connected(kStart);
  host(session, kNegotiation3270);
  session.take_output();
}

// A 5250 logon screen with the same two fields.
constexpr const char* kNegotiation5250 =
    "IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD IAC DO BINARY "
    "IAC WILL BINARY";

/// Return a 5250 record that the host sends.
/// @param data  The commands.
std::string record5250(const std::string& data) {
  const std::size_t length = bytes(data).size() + 10;
  constexpr const char* kDigits = "0123456789abcdef";
  return std::string("00 ") + kDigits[length >> 4] + kDigits[length & 15] + " 12 a0 00 00 04 00 00 03 " + data + " IAC EOR";
}

/// Return the text before the first wait for the cursor. Use it to compare
/// the other lines of a macro.
std::string lines(std::initializer_list<const char*> items) {
  std::string out;
  for (const char* item : items) {
    out += std::string(item) + "\r\n";
  }
  return out;
}

}  // namespace

TEST(macro_wait_steps) {
  using Subject = WaitStep::Subject;
  CHECK(wait_step("[wait app]").subject == Subject::Application);
  CHECK(wait_step("[WAIT INP INH]").subject == Subject::Input);
  CHECK(wait_step("[wait sys]").subject == Subject::System);
  CHECK(wait_step("[wait trn]").subject == Subject::Transition);
  CHECK(wait_step("[pause]") == WaitStep{.time = 1000ms});
  CHECK(wait_step("wait 250 milliseconds") == WaitStep{.time = 250ms});
  CHECK(wait_step("wait 2 minutes") == WaitStep{.time = 120s});
  CHECK(wait_step("wait 10 sec until cursor at (22,7)") ==
        (WaitStep{.subject = Subject::Cursor, .time = 10s, .row = 22, .column = 7}));
  CHECK(wait_step("wait 10 sec until FieldAttribute 0000 at (22,6)") ==
        (WaitStep{.subject = Subject::Attribute, .time = 10s, .row = 22, .column = 6}));
  CHECK(wait_step("wait while \"A) B\" at ( 2 , 9 )") ==
        (WaitStep{.subject = Subject::Text, .inverse = true, .row = 2, .column = 9, .text = "A) B"}));
  CHECK(wait_step("[wait until \"READY\"]") == (WaitStep{.subject = Subject::Text, .text = "READY"}));
}

TEST(macro_files) {
  const Macro macro = Macro::read(
      "Description =Start the day\r\n; a comment\r\n\"user name  \r\n\"say \"\"\r\n[tab field] [pf3]\r\nmacro other\r\n"
      "label again\r\n[input nd]\r\nrun calc.exe 1\r\nexpress TSO1\r\ngoto Again",
      false);
  CHECK_EQ(macro.error(), "");
  CHECK_EQ(macro.description(), "Start the day");
  CHECK_EQ(macro.steps().size(), 9u);
  CHECK(std::get<Action>(macro.steps()[0].what) == Action(TypeText{"user name  "}));
  CHECK(std::get<Action>(macro.steps()[1].what) == Action(TypeText{"say \""}));
  CHECK(std::get<Action>(macro.steps()[2].what) == Action(Key::Tab));
  CHECK(std::get<Action>(macro.steps()[3].what) == Action(Key::Pf3));
  CHECK_EQ(macro.steps()[3].line, 5);
  CHECK(std::get<Action>(macro.steps()[4].what) == Action(RunMacro{"other"}));
  CHECK(std::get<AskStep>(macro.steps()[5].what).hidden);
  CHECK_EQ(std::get<RunStep>(macro.steps()[6].what).command, "calc.exe 1");
  CHECK_EQ(macro.after_label("AGAIN"), 5u);
  // Text in the code page of Windows.
  CHECK(std::get<Action>(Macro::read("\"\xe9t\xe9", false).steps()[0].what) == Action(TypeText{"\xc3\xa9t\xc3\xa9"}));
  // Control characters are only for a VT host.
  CHECK(std::get<Action>(Macro::read("\"ls#M", true).steps()[0].what) == Action(TypeText{"ls\r"}));
}

TEST(macro_errors) {
  CHECK_EQ(Macro::read("[enter]\n[unknown key]\n", false).error(),
           "Line 2: this version does not know the step [unknown key].");
  CHECK_EQ(Macro::read("goto x", false).error(), "Line 1: there is no label x.");
  for (const char* line : {"wait", "wait 10", "wait 10 days", "wait until", "wait until cursor at (0,1)", "[wait x]",
                           "wait until cursor at (1,2", "[enter", "[pause", "[input", "[wait app", "wait until \"\""}) {
    CHECK(!Macro::read(line, false).error().empty());
  }
  // A long line must not use all memory of the stack.
  std::string line;
  for (int i = 0; i < 100'000; ++i) {
    line += "[tab field]";
  }
  CHECK_EQ(Macro::read(line, false).steps().size(), 100'000u);
  CHECK(is_script("[PCOMM SCRIPT HEADER]\r\nLANGUAGE=VBSCRIPT"));
  CHECK(!is_script("[wait app]"));
}

TEST(macro_waits_for_the_host) {
  Session3270 session{{}};
  Stage stage(session);
  CHECK(stage.start("[wait app]\n\"BOB\n[enter]\n[wait inp inh]\nwait 5 sec until \"READY\" at (1,2)\n\"GO\n[pause]\n\"ON\n"));
  CHECK(stage.run().empty());
  connect3270(session);
  CHECK(stage.run().empty());
  CHECK(stage.player.playing());
  host(session, kLogon3270);
  CHECK_EQ(stage.run(), bytes("7d 40 4a 11 40 c7 \"BOB\" IAC EOR"));
  CHECK(stage.run(60s).empty());  // The time of the next wait starts later.
  CHECK(stage.player.playing());
  host(session, kReady3270);
  stage.run();
  CHECK_EQ(test::screen_text(session.screen(), 1, 9, 4), "GO  ");
  stage.run(999ms);
  CHECK(stage.player.playing());
  stage.run(1ms);
  CHECK(!stage.player.playing());
  CHECK_EQ(stage.player.error(), "");
  CHECK_EQ(test::screen_text(session.screen(), 1, 9, 4), "GOON");
}

TEST(macro_continues_after_the_time) {
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  Stage stage(session);
  CHECK(stage.start("wait 2 sec until \"NEVER\"\nwait while \"NEVER\"\nwait until FieldAttribute 00 at (1,7)\n"
                    "wait until cursor at (1,8)\n\"A"));
  stage.run(0ms);
  stage.run(1999ms);
  CHECK(stage.player.playing());
  stage.run(1ms);
  CHECK(!stage.player.playing());
  CHECK_EQ(test::screen_text(session.screen(), 1, 8, 1), "A");
}

TEST(macro_loops_and_other_macros) {
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  Stage stage(session);
  stage.owner.files["part"] = "\"B\n[edit-copy]\nrun tool";
  CHECK(stage.start("\"A\nmacro part\n\"C\nlabel x\ngoto x\n"));
  stage.run();
  CHECK_EQ(test::screen_text(session.screen(), 1, 8, 3), "ABC");
  CHECK(stage.owner.commands == std::vector<Command>{Command::Copy});
  CHECK(stage.owner.programs == std::vector<std::string>{"tool"});
  // A loop does not stop the program, and the user can stop it.
  CHECK(stage.player.playing());
  stage.player.stop();
  CHECK(!stage.player.playing());
  CHECK(stage.start("[quit]\n\"X"));
  stage.run();
  CHECK_EQ(test::screen_text(session.screen(), 1, 8, 4), "ABC ");
  CHECK(stage.start("macro main\n"));
  for (int i = 0; i < 10; ++i) {
    stage.run();
  }
  CHECK(!stage.player.playing());
  CHECK_EQ(stage.player.error(), "Macro main. Line 1: Too many macros start other macros.");
}

TEST(macro_stops_after_an_error) {
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  Stage stage(session);
  CHECK(stage.start("[left]\n\"AB"));
  stage.run();
  CHECK(!stage.player.playing());
  CHECK_EQ(stage.player.error(), "Macro main. Line 2: The keyboard is locked, because the screen does not accept the input.");
  CHECK(stage.start("[reset]\n[home]\n\"OK"));
  stage.run();
  CHECK_EQ(stage.player.error(), "");
  CHECK_EQ(test::screen_text(session.screen(), 1, 8, 2), "OK");
  CHECK(stage.start("run missing\n\"NO"));
  stage.run();
  CHECK(!stage.player.playing());
  CHECK(!stage.start("macro"));
  CHECK(stage.start("macro nothing"));
  stage.run();
  CHECK_EQ(stage.player.error(), "Macro main. Line 1: There is no macro with the name nothing.");
}

TEST(recorded_logon_3270) {
  const auto logon = [](Session& session, bool ahead) {
    type(session, "BXB");
    session.key(Key::Backspace);
    session.key(Key::Backspace);
    type(session, "OB");
    session.key(Key::Tab);
    type(session, "SECRET");
    session.key(Key::Backspace);
    type(session, "T");
    session.key(Key::Enter);
    if (ahead) {
      type(session, "GO");
    }
  };
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  MacroRecorder recorder("Logon");
  session.set_listener(&recorder);
  logon(session, true);
  const Bytes sent = session.take_output();
  host(session, kReady3270);
  const std::string macro = recorder.finish(session);
  CHECK_EQ(macro, lines({"Description =Logon", "[wait app]", "[wait inp inh]", "\"BOB", "[tab field]", "[input nd]",
                         "[enter]", "[wait inp inh]", "wait 10 sec until cursor at (1,9)", "\"GO"}));

  Session3270 second{{}};
  connect3270(second);
  Stage stage(second);
  CHECK(stage.start(macro));
  host(second, kLogon3270);
  CHECK(stage.run().empty());
  CHECK(stage.player.question().has_value() && stage.player.question()->hidden);
  stage.player.answer("SECRET");
  CHECK_EQ(stage.run(), sent);
  host(second, kReady3270);
  stage.run();
  CHECK(!stage.player.playing());
  CHECK_EQ(test::screen_text(second.screen(), 1, 9, 2), "GO");
}

TEST(recorded_express_logon) {
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  MacroRecorder recorder("", "TSO1");
  session.set_listener(&recorder);
  type(session, "BOB");
  session.key(Key::Tab);
  type(session, "SECRET");
  session.key(Key::Enter);
  CHECK_EQ(recorder.finish(session), lines({"Description =", "express TSO1", "[wait app]", "[wait inp inh]",
                                            "\")USR.ID(", "[tab field]", "\")PSS.WD(", "[enter]"}));
}

TEST(recorded_mouse_and_pause) {
  Session3270 session{{}};
  connect3270(session);
  host(session, kLogon3270);
  MacroRecorder recorder("");
  session.set_listener(&recorder);
  session.mouse({.position = 80 + 4});
  recorder.pause(true, session);
  type(session, "x");
  session.key(Key::Reset);
  recorder.pause(false, session);
  recorder.add(Command::Paste, session);
  CHECK_EQ(recorder.finish(session),
           lines({"Description =", "[wait app]", "[wait inp inh]", "[down]", "[left]", "[left]", "[left]", "[edit-paste]"}));
}

TEST(recorded_logon_5250) {
  // Clear Unit, then Write to Display with a user field and a password field.
  const std::string logon = record5250(
      "04 40 04 11 00 08 11 01 01 \"USER\" 11 01 07 1d 40 00 20 00 08 11 02 01 \"PASS\" 11 02 07 1d 40 00 27 00 08 "
      "13 01 08 04 52 00 00");
  const std::string ready = record5250("04 40 04 11 00 08 11 01 01 \"READY\" 11 01 08 1d 40 00 20 00 08 13 01 09 04 52 00 00");
  const auto connect = [&](Session& session) {
    session.connected(kStart);
    host(session, kNegotiation5250);
    session.take_output();
  };
  Session5250 session{{}};
  connect(session);
  host(session, logon);
  MacroRecorder recorder("Logon");
  session.set_listener(&recorder);
  type(session, "BOB");
  session.key(Key::Tab);
  type(session, "SECRET");
  session.key(Key::Enter);
  const Bytes sent = session.take_output();
  host(session, ready);
  session.key(Key::Pf3);
  const std::string macro = recorder.finish(session);
  CHECK_EQ(macro, lines({"Description =Logon", "[wait app]", "[wait inp inh]", "\"BOB", "[tab field]", "[input nd]",
                         "[enter]", "[wait inp inh]", "wait 10 sec until cursor at (1,9)", "[pf3]"}));

  Session5250 second{{}};
  connect(second);
  Stage stage(second);
  CHECK(stage.start(macro));
  host(second, logon);
  CHECK(stage.run().empty());
  stage.player.answer("SECRET");
  CHECK_EQ(stage.run(), sent);
  host(second, ready);
  CHECK(!stage.run().empty());
  CHECK(!stage.player.playing());
}

TEST(recorded_logon_vt) {
  /// A host that shows the user name and not the password.
  const auto say = [](Session& session, const std::string& text) {
    session.receive(Bytes(text.begin(), text.end()), kStart);
  };
  const auto connect = [&](Session& session) {
    session.connected(kStart);
    host(session, "FF FB 01 FF FB 00 FF FD 00");
    session.take_output();
  };
  SessionVt session{{}};
  connect(session);
  say(session, "Welcome\r\nlogin: ");
  MacroRecorder recorder("Logon");
  session.set_listener(&recorder);
  for (const char c : std::string("bob")) {
    session.type(static_cast<char32_t>(c));
    say(session, std::string(1, c));
  }
  session.key(Key::Enter);
  say(session, "\r\nPassword: ");
  type(session, "secret");
  session.key(Key::Enter);
  say(session, "\r\n$ ");
  type(session, "x");  // One key of a program that shows nothing.
  session.type(3);
  const std::string macro = recorder.finish(session);
  CHECK_EQ(macro, lines({"Description =Logon", "[wait app]", "[wait inp inh]", "wait 10 sec until \"login:\" at cursor", "\"bob",
                         "[enter]", "[wait inp inh]", "wait 10 sec until \"Password:\" at cursor", "[input nd]", "[enter]",
                         "[wait inp inh]", "wait 10 sec until \"$\" at cursor", "\"x", "\"#C"}));

  SessionVt second{{}};
  connect(second);
  Stage stage(second);
  CHECK(stage.start(macro));
  CHECK(stage.run().empty());
  say(second, "Welcome\r\nA new line\r\nlogin: ");
  CHECK_EQ(stage.run(), bytes("'bob' 0d"));
  say(second, "bob\r\nPassword: ");
  CHECK(stage.run().empty());
  stage.player.answer("secret");
  CHECK_EQ(stage.run(), bytes("'secret' 0d"));
  say(second, "\r\n$ ");
  CHECK_EQ(stage.run(), bytes("'x' 03"));
  CHECK(!stage.player.playing());
}
