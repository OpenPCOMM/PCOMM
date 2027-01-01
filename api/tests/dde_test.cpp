// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the DDE conversations. The layouts of the data are from the
// public manual of the emulator programming interfaces.
#include "api_host.h"
#include "openpcomm/dde_topic.h"

using namespace openpcomm;
using test::TestEmulator;
using test::TestSession;

namespace {

/// Windows for the conversations, with an emulator that has one session.
class TestDde : public DdeSystem {
 public:
  TestDde() { emulator.add(TestSession::make_3270('A')); }

  ApiTransport& transport() override { return emulator; }
  std::uint64_t new_client() override { return ++clients_; }
  const PcCodePage& code_page() override { return *PcCodePage::find(1252); }
  std::optional<Bytes> read_shared(const std::string& name, std::size_t size) override {
    const auto found = memory.find(name);
    return found == memory.end() ? std::nullopt : std::optional(Bytes(found->second.begin(), found->second.begin() + static_cast<int>(size)));
  }
  bool write_shared(const std::string& name, ByteView data) override {
    memory[name].assign(data.begin(), data.end());
    return true;
  }
  std::unique_ptr<DdeTopic> open(const std::string& topic, bool old = false) { return make_dde_topic(*this, topic, old); }
  TestSession& session() { return emulator.at('A'); }
  /// Tell the service about changes of the session.
  void changed() { emulator.service.changed(session(), true); }

  TestEmulator emulator;
  std::map<std::string, Bytes> memory;

 private:
  std::uint64_t clients_ = 100;
};

/// Return the text of an answer to its first null.
std::string text_of(const Bytes& data) { return {data.begin(), std::ranges::find(data, 0)}; }
std::string text_of(const DdeAnswer& answer) { return answer.code == 0 ? text_of(answer.data) : "code " + std::to_string(answer.code); }
/// Return the data of a request as text.
std::string ask(DdeTopic& topic, const std::string& item) { return text_of(topic.request(item, kDdeText)); }

/// Make a structure of numbers with two bytes, and a text.
Bytes words(std::initializer_list<int> numbers, std::string_view text = {}) {
  Bytes out;
  for (const int number : numbers) {
    out.push_back(static_cast<std::uint8_t>(number));
    out.push_back(static_cast<std::uint8_t>(number >> 8));
  }
  out.insert(out.end(), text.begin(), text.end());
  out.push_back(0);
  return out;
}
Bytes chars(std::string_view text) { return words({}, text); }
int word_at(const Bytes& data, std::size_t at) { return data[at] | data[at + 1] << 8; }

}  // namespace

TEST(dde_items) {
  const auto item = DdeItem::parse(" string( 1, 0,\"say \"\"hi\"\", now\" ) ");
  CHECK(item.has_value());
  CHECK_EQ(item->name, std::string("STRING"));
  CHECK_EQ(item->number(1).value(), 0);
  CHECK_EQ(item->text(2), std::string("say \"hi\", now"));
  CHECK(item->parameters[2].quoted && !item->parameters[1].quoted);
  CHECK(!item->number(2) && !item->number(7));
  CHECK(!DdeItem::parse("EPS(1,2") && !DdeItem::parse("EPS(\"a)") && !DdeItem::parse("EPS(\"a\" 2)"));
}

TEST(dde_system) {
  TestDde dde;
  const auto topic = dde.open("SYSTEM");
  CHECK_EQ(ask(*topic, "Topics"), std::string("System\tSessionA"));
  CHECK_EQ(ask(*topic, "Status"), std::string("A\t370\t3270\tNormal\r\n"));
  CHECK_EQ(ask(*topic, "Formats"), std::string("CF_TEXT\tCF_DSPTEXT"));
  CHECK_EQ(ask(*topic, "PS"), std::string("code 9"));
  CHECK_EQ(topic->request("Topics", kDdeStructure).code, 6);
  CHECK_EQ(topic->request("Topics", 2).code, 6);
  CHECK(!dde.open("SessionB") && !dde.open("SessA") && !dde.open("LUB_x") && dde.open("sessa_x") && dde.open("LUA_x"));
  dde.session().permit(false);
  CHECK(!dde.open("SessionA"));
  CHECK_EQ(dde_application(SessionType::Display5250, false), std::string("IBM525032"));
  CHECK(is_dde_application("ibm3270") && !is_dde_application("IBM"));
}

TEST(dde_conversion) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  Bytes data(512);
  std::ranges::copy(std::string_view("source"), data.begin());
  std::ranges::copy(std::string_view("target"), data.begin() + 256);
  data.insert(data.end(), {1, 3, 0, 8, 0});
  dde.memory["source"] = {'A', 'b', '1', 'x'};
  CHECK_EQ(topic->poke("CONV", kDdeStructure, data), 0);
  CHECK_EQ(dde.memory["target"], (Bytes{0xc1, 0x82, 0xf1}));
  std::swap(dde.memory["source"], dde.memory["target"]);
  data[512] = 2;
  CHECK_EQ(topic->poke("CONV", kDdeStructure, data), 0);
  CHECK_EQ(dde.memory["target"], (Bytes{'A', 'b', '1'}));
  data[515] = 2;
  CHECK_EQ(topic->poke("CONV", kDdeStructure, data), 0x1000);
  data[512] = 3;
  CHECK_EQ(topic->poke("CONV", kDdeStructure, data), 0x0200);
  CHECK_EQ(topic->poke("CONV", 2, data), 0x0600);
}

TEST(dde_screen) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  // The size, the rows, the columns, then the text with the ends of rows.
  const Bytes text = topic->request("PS", kDdeText).data;
  CHECK_EQ(text_of(text).substr(0, 20), std::string("1920\t0024\t0080\t USER"));
  const std::size_t fields = 15 + 1920 + 23 * 2 + 1;  // The formula of the manual: the text and its null.
  CHECK_EQ(text_of(Bytes(text.begin() + fields, text.end())).substr(0, 18), std::string("\t0006\t0001\t0005\t\xe0\t"));
  const Bytes data = topic->request("PS", kDdeStructure).data;
  CHECK_EQ(word_at(data, 0), 1920);
  CHECK_EQ(word_at(data, 8), 6);
  const std::size_t list = 12 + static_cast<std::size_t>(word_at(data, 10));
  CHECK_EQ(word_at(data, list + 6), 7);  // The second field: its start, its length, its attribute.
  CHECK_EQ(word_at(data, list + 8), 22);
  CHECK_EQ(data[list + 10], 0xc0);
  // The fields of a 16-bit program start with the attribute.
  const Bytes old = dde.open("SessA_x", true) ? dde.open("SessionA", true)->request("PS", kDdeStructure).data : Bytes{};
  CHECK_EQ(old[list + 6], 0xc0);
  CHECK_EQ(word_at(old, list + 8), 7);

  CHECK_EQ(ask(*topic, "EPS(0,6,0)"), std::string("0000\t0006\t0001\t0080\t USER "));
  CHECK_EQ(ask(*topic, "EPS(3,1,1)"), std::string("0001\t0005\t0001\t0080\tUSER "));
  CHECK_EQ(ask(*topic, "EPS(1919,2,0)"), std::string("code 1"));
  CHECK_EQ(topic->request("EPS", kDdeStructure).code, 1);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({1920, 1, 0, 0})), 1);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({1, 1920, 0, 0})), 2);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({1, 1, 0, 2})), 3);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({1, 1, 2, 0})), 4);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({0, 200, 0, 0}, "PASS")), 0);
  CHECK_EQ(word_at(topic->request("STRING", kDdeStructure).data, 0), 81);
  CHECK_EQ(word_at(topic->request("EPS", kDdeStructure).data, 2), 200);
  CHECK_EQ(topic->poke("EPSCOND", kDdeStructure, words({0, 20, 0, 0}, "PASS")), 0);
  CHECK_EQ(topic->request("STRING", kDdeStructure).code, 2);
  CHECK_EQ(ask(*topic, "STRING(1,1,\"PASS\")"), std::string("0081"));
  CHECK_EQ(ask(*topic, "STRING(60,0,\"USER\")"), std::string("0001"));
  CHECK_EQ(ask(*topic, "STRING(60,0,\"PASS\")"), std::string("None"));

  CHECK_EQ(ask(*topic, "FIELD(1,\"  \")"), std::string("Formatted\t1\t0\t0\t0\t0001\t0005"));
  CHECK_EQ(ask(*topic, "FIELD(1,\"NU\")"), std::string("Formatted\t0\t0\t0\t0\t0007\t0022"));
  CHECK_EQ(topic->request("FIELD", kDdeStructure).data, (Bytes{1, 0, 5, 0, 0xe0, 0}));

  CHECK_EQ(ask(*topic, "TRIMRECT"), std::string("code 9"));
  dde.session().marked = Block{0, 1, 2, 4};
  CHECK_EQ(ask(*topic, "TRIMRECT"), std::string("USER\r\nPASS"));
  CHECK_EQ(ask(*topic, "TRIMRECT(1,1,1,2)"), std::string("PA"));
  CHECK_EQ(ask(*topic, "TRIMRECT(1,82)"), std::string("US\r\nPA"));
  CHECK_EQ(ask(*topic, "SSTAT"), std::string("Normal\tDDE\t80\t24\t7\t0\tSized\t1\t0\t4\t1\t0\t0000"));
  const std::string area = ask(*topic, "OIA");
  CHECK_EQ(area.size(), std::size_t{80});
  CHECK_EQ(topic->request("OIA", kDdeStructure).data.size(), std::size_t{80});
}

TEST(dde_input) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  CHECK_EQ(topic->poke("EPS(7,1)", kDdeText, chars("guest")), 0);
  CHECK_EQ(ask(*topic, "EPS(7,6,0)").substr(20), std::string("guest "));
  CHECK_EQ(topic->poke("EPS", kDdeStructure, words({27, 1}, "abcd")), 7);
  CHECK_EQ(topic->poke("EPS", kDdeStructure, words({1, 0}, "abcd")), 5);
  CHECK_EQ(topic->poke("EPS", kDdeStructure, words({1920, 0}, "abcd")), 1);
  CHECK_EQ(topic->poke("EPS", kDdeStructure, words({7, 0})), 2);
  CHECK_EQ(topic->poke("EPS", kDdeStructure, words({7, 5}, "a")), 3);

  const auto cursor = [&] { return dde.session().session().screen().cursor(); };
  CHECK_EQ(topic->poke("SETCURSOR", kDdeText, chars("R1C7")), 0);
  CHECK_EQ(cursor(), 87);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeText, chars("7")), 0);
  CHECK_EQ(cursor(), 7);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeStructure, words({1, 1, 9})), 0);
  CHECK_EQ(cursor(), 89);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeStructure, words({2, 1, 9})), 1);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeStructure, words({0, 1920, 0})), 2);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeStructure, words({1, 24, 9})), 3);
  CHECK_EQ(topic->poke("SETCURSOR", kDdeStructure, words({1, 1, 80})), 4);

  // Text at a position without input locks the keyboard. The reset unlocks
  // it, and the second try has the same result.
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({0, 2}, "a")), 0);
  topic->poke("SETCURSOR", kDdeText, chars("0"));
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({0, 2}, "a")), 9);
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({1, 1}, "@R@0admin@E")), 0);
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({0, 0}, "a")), 1);
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({2, 1}, "a")), 2);
  CHECK_EQ(topic->poke("KEYS", kDdeText, chars("a")), 6);
  // The host works, thus the answer comes later.
  CHECK_EQ(topic->poke("KEYS", kDdeStructure, words({0, 1}, "b")), kDdePending);
  CHECK(!topic->finish());
  dde.session().screens = {test::kLogonScreen};
  dde.emulator.sleep(std::chrono::milliseconds(1));
  CHECK_EQ(topic->finish().value(), 0);
  CHECK_EQ(ask(*topic, "EPS(7,2,0)").substr(20), std::string("b "));
}

TEST(dde_commands) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  TestSession& session = dde.session();
  CHECK_EQ(topic->execute("[WINDOW(MAXIMIZE)]"), 0);
  CHECK_EQ(session.window_state.flags, static_cast<int>(ApiWindow::kMaximized));
  CHECK_EQ(topic->execute("[window(cngname, \"My host\")]"), 0);
  CHECK_EQ(session.names[ApiName::Window], std::string("My host"));
  CHECK_EQ(topic->execute("[KEYBOARD(LOCK)]"), 0);
  CHECK(dde.emulator.service.take_key(session, U'a'));
  CHECK_EQ(topic->execute("[KEYBOARD(UNLOCK)]"), 0);
  CHECK(!dde.emulator.service.take_key(session, U'a'));
  CHECK_EQ(topic->execute("[WINDOW(JUMP)]"), 9);
  CHECK_EQ(topic->execute("WINDOW(HIDE)"), 9);

  CHECK_EQ(topic->execute("[SENDKEY(\"RDRL\", enter, macro next, wait inp inh)]"), kDdePending);
  CHECK_EQ(session.macro, std::string("\"RDRL\"\n[enter]\nmacro next\n[wait inp inh]\n"));
  CHECK(!topic->finish());
  CHECK_EQ(dde.open("SessionA")->execute("[SENDKEY(enter)]"), 9);  // The first one plays.
  session.end_macro(false);
  CHECK_EQ(topic->finish().value(), 0);
  CHECK_EQ(topic->execute("[SENDKEY(no such key)]"), 9);
  CHECK_EQ(topic->execute("[WAIT(\"8 seconds until \"\"ABCDEF\"\" at (2,9)\")]"), kDdePending);
  CHECK_EQ(session.macro, std::string("[wait 8 seconds until \"ABCDEF\" at (2,9)]\n"));
  session.end_macro(true);
  CHECK_EQ(topic->finish().value(), 9);
  CHECK_EQ(topic->execute("[WAIT(\"8 years\")]"), 9);

  session.transfer_state.state = ApiProgress::State::Running;
  CHECK_EQ(topic->execute("[SEND(\"c:\\a b.txt\",\"a text a\",\"ASCII CRLF\")]"), kDdePending);
  CHECK_EQ(session.transfer_command, std::string("send \"c:\\a b.txt\" a text a ( ASCII CRLF 0"));
  session.transfer_state.state = ApiProgress::State::Complete;
  CHECK_EQ(topic->finish().value(), 0);
}

// Each name of the table SENDKEY in the manual is a step of a macro.
TEST(dde_key_names) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  for (const char* name :
       {"alt cursor", "sys attn", "backspace", "backtab", "backtab word", "clear", "cursor blink", "down", "left", "right",
        "cursor select", "up", "delete char", "delete word", "device cancel", "dup", "edit-clear", "edit-copy", "edit-cut",
        "edit-paste", "edit-undo", "end field", "enter", "erase eof", "erase field", "erase input", "fast down", "fast left",
        "fast right", "fast up", "field exit", "field mark", "field +", "field -", "help", "home", "host print", "input",
        "input nd", "insert", "mark down", "mark left", "mark right", "mark up", "move down", "move left", "move right",
        "move up", "newline", "page down", "pause", "page up", "local copy", "pa1", "pa2", "pa3", "pf1", "pf24", "quit",
        "reset", "rtm", "roll down", "roll up", "rule", "sys req", "tab field", "tab word", "test request", "unmark",
        "wait app", "wait sys", "wait trn", "wait inp inh", "vt compose", "vt find", "vt hold", "vt insert", "vt next",
        "vt numpad 0", "vt numpad minus", "vt numpad enter", "vt pf1", "vt prev", "vt remove", "vt select", "vt user f6"}) {
    const int code = topic->execute("[SENDKEY(" + std::string(name) + ")]");
    if (code != kDdePending) {
      CHECK_EQ(std::string(name), std::string("a known name"));
    }
    dde.session().end_macro(false);
    topic->finish();
  }
}

TEST(dde_links) {
  TestDde dde;
  const auto topic = dde.open("SessA_all");
  CHECK_EQ(ask(*topic, "PS"), std::string("code 9"));  // This topic has only links.
  CHECK_EQ(topic->advise("PS", kDdeText, false, false), 0);
  CHECK_EQ(topic->advise("ps", kDdeText, false, false), 1);
  CHECK_EQ(topic->advise("SSTAT", kDdeText, false, false), 9);
  CHECK(topic->poll().empty());
  dde.session().show("f5 c3 11 40 40 \"Hello!\"");
  dde.changed();
  const auto notices = topic->poll();
  CHECK_EQ(notices.size(), std::size_t{1});
  CHECK_EQ(notices[0].item, std::string("PS"));
  CHECK_EQ(text_of(*notices[0].data).substr(15, 6), std::string("Hello!"));
  CHECK(topic->poll().empty());
  CHECK_EQ(topic->unadvise("PS"), 0);
  CHECK_EQ(topic->unadvise("PS"), 1);

  // A link that waits for a text, and a link for a rectangle.
  CHECK_EQ(topic->advise("PS(0,5,1,\"Ready\")", kDdeText, true, true), 0);
  CHECK_EQ(topic->advise("TRIMRECT(0,0,0,4)", kDdeText, false, false), 0);
  const auto show = [&](const char* screen) {
    dde.session().show(screen);
    dde.changed();
    return topic->poll();
  };
  const auto first = show("f5 c3 11 40 40 \"ready\"");
  CHECK_EQ(first.size(), std::size_t{1});
  CHECK_EQ(text_of(*first[0].data), std::string("ready"));
  const auto second = show("f5 c3 11 40 40 \"Ready\"");
  CHECK_EQ(second.size(), std::size_t{2});
  CHECK(!second[0].data && second[0].wants_answer);
  // The next notice comes after the answer of the program.
  show("f5 c3 11 40 40 \"Ready 2\"");
  CHECK(topic->poll().empty());
  topic->answered("PS(0,5,1,\"Ready\")");
  CHECK_EQ(topic->poll().size(), std::size_t{1});
  CHECK_EQ(topic->unadvise({}), 0);
  CHECK(!topic->has_links());

  CHECK_EQ(topic->poke("PSCOND", kDdeStructure, words({0, 5, 0, 0}, "READY")), 0);
  CHECK_EQ(topic->advise("PS", kDdeStructure, false, false), 0);
  CHECK_EQ(show("f5 c3 11 40 40 \"ready\"").size(), std::size_t{1});
  CHECK(show("f5 c3 11 40 40 \"other\"").empty());
  CHECK_EQ(topic->poke("PSCOND", kDdeStructure, words({0, 5, 0, 0}, "READY")), 1);
}

TEST(dde_intercept) {
  TestDde dde;
  const auto topic = dde.open("SessionA");
  TestSession& session = dde.session();
  SessionService& service = dde.emulator.service;
  CHECK_EQ(topic->request("KEYS", kDdeStructure).code, 2);
  CHECK_EQ(topic->advise("KEYS", kDdeStructure, false, false), 0);
  CHECK(service.take_key(session, U'a') && service.take_key(session, api_key(Key::EraseEndOfField)));
  CHECK_EQ(*topic->poll()[0].data, words({0}, "a"));
  CHECK_EQ(*topic->poll()[0].data, words({1}, "erase eof"));
  CHECK_EQ(topic->request("KEYS", kDdeText).data, chars("erase eof"));
  CHECK_EQ(dde.open("SessA_x")->advise("KEYS", kDdeStructure, false, false), 9);

  CHECK_EQ(topic->advise("CLOSE", kDdeText, false, false), 0);
  CHECK(service.closing(session));
  CHECK_EQ(text_of(*topic->poll()[0].data), std::string("0001"));
  CHECK_EQ(topic->unadvise("CLOSE"), 0);
  CHECK(!service.closing(session));

  CHECK_EQ(topic->poke("MOUSE", kDdeText, chars("lT")), 0);
  CHECK_EQ(topic->poke("MOUSE", kDdeText, chars("x")), 2);
  CHECK_EQ(topic->advise("MOUSE", kDdeText, false, false), 0);
  CHECK(!service.take_click(session, kLeftClick | kSingleClick, 82));
  CHECK(service.take_click(session, kRightClick | kDoubleClick, 82));
  CHECK_EQ(text_of(*topic->poll()[0].data), std::string("0082\t0001\t0002\t1920\t0024\t0080\tR\tD\tPASS"));
  Bytes flags(24);
  flags[0] = flags[12] = 1;
  CHECK_EQ(topic->poke("MOUSE", kDdeStructure, flags), 0);
  CHECK(service.take_click(session, kLeftClick | kSingleClick, 0) && !service.take_click(session, kRightClick | kSingleClick, 0));
  topic->poll();
  CHECK_EQ(topic->request("MOUSE", kDdeStructure).data, words({0, 0, 0, 1920, 24, 80, 1, 1}));

  dde.emulator.remove('A');
  CHECK(topic->ended());
}

namespace {

/// The menu of a window, which keeps the changes.
class TestMenu : public DdeMenu {
 public:
  /// What stays after the conversation deletes the menu.
  struct State {
    std::vector<DdeMenuChange> changes;
    bool enabled = true, active = true;
    std::function<void(std::uint32_t)> select;
  };
  explicit TestMenu(State& state) : state_(state) {}
  std::uint32_t create() override { return 0x12345; }
  bool change(const DdeMenuChange& change) override {
    state_.changes.push_back(change);
    return change.command != 99;
  }
  void enable(bool enable) override { state_.enabled = enable; }
  bool active() override { return state_.active; }
  void set_select_handler(std::function<void(std::uint32_t)> handler) override { state_.select = std::move(handler); }

 private:
  State& state_;
};

}  // namespace

TEST(dde_menu) {
  TestDde dde;
  CHECK_EQ(dde_menu_session("3270menusb").value(), 'B');
  CHECK(!dde_menu_session("3270MenuS") && !dde_menu_session("3270MenuS1") && !dde_menu_session("SessionA"));
  TestMenu::State state;
  auto topic = make_dde_menu_topic(dde, std::make_unique<TestMenu>(state), false);
  CHECK_EQ(topic->request("CREATEMENU", kDdeStructure).data, (Bytes{0x45, 0x23, 1, 0}));
  CHECK_EQ(topic->request("CREATEMENU", kDdeText).code, 6);
  CHECK_EQ(topic->request("Topics", kDdeStructure).code, 9);

  // A menu in the bar, and a command before the command 7.
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0, 0, 0x2345, 1, 0, 0x100, 0}, "My Menu")), 0);
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0x2345, 1, 300, 0, 7, 0, 9}, "Send")), 0);
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0x2345, 1, 300, 0, 2, 0x200, 0x400})), 0);
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0, 0, 99, 0, 0, 0x100, 0})), 1);
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0, 0, 1, 0, 0, 0x101, 0})), 1);
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({0, 0})), 1);
  using Kind = DdeMenuChange::Kind;
  CHECK(state.changes[0].kind == Kind::Append && state.changes[0].menu == 0 && state.changes[0].command == 0x12345);
  CHECK_EQ(state.changes[0].text, std::string("My Menu"));
  CHECK(state.changes[1].kind == Kind::Insert && state.changes[1].place == 7 && !state.changes[1].by_position);
  CHECK_EQ(state.changes[1].state, DdeMenuChange::kGrayed | DdeMenuChange::kChecked);
  CHECK(state.changes[2].kind == Kind::Delete && state.changes[2].by_position && state.changes[2].place == 2);

  // The window accepts no input until the program answers.
  state.select(300);
  CHECK_EQ(topic->advise("SELECTMENU", kDdeText, false, true), 6);
  CHECK_EQ(topic->advise("SELECTMENU", kDdeStructure, false, true), 0);
  CHECK(topic->poll().empty());
  state.select(301);
  const auto notices = topic->poll();
  CHECK_EQ(notices.size(), std::size_t{1});
  CHECK_EQ(word_at(*notices[0].data, 0), 301);
  CHECK(!state.enabled);
  topic->answered("SELECTMENU");
  CHECK(state.enabled);
  state.select(302);
  CHECK_EQ(topic->poll().size(), std::size_t{1});
  topic.reset();
  CHECK(state.enabled);

  topic = make_dde_menu_topic(dde, std::make_unique<TestMenu>(state), true);
  CHECK_EQ(topic->request("CREATEMENU", kDdeStructure).data, (Bytes{0x45, 0x23}));
  CHECK_EQ(topic->poke("CHANGEMENU", kDdeStructure, words({5, 7, 300, 0, 0}, "Old")), 0);
  CHECK(state.changes.back().place == 7 && state.changes.back().command == 300 && state.changes.back().menu == 5);
  state.active = false;
  CHECK(topic->ended());
}
