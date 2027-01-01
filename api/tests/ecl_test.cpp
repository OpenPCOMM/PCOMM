// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the C++ host access classes and of the functions behind them.
#include "../sdk/eclall.hpp"

#include <list>

#include "../sdk/errorids.hpp"
#include "api_host.h"
#include "openpcomm/ecl_system.h"

using namespace openpcomm;
using namespace test;

namespace {

/// The system for the classes. The test itself calls the functions that look
/// for events.
class TestSystem final : public EclSystem {
 public:
  ApiTransport& transport() override { return *emulator; }
  std::uint64_t new_client() override { return 1ull << 32 | ++clients_; }
  const PcCodePage& code_page() override { return *PcCodePage::find(1252); }
  std::unique_ptr<EclTask> repeat(std::function<bool()> step) override {
    steps_.push_back(std::move(step));
    return std::make_unique<Task>(steps_, std::prev(steps_.end()));
  }
  /// Look for events one time.
  void run() {
    for (auto& step : steps_) {
      step();
    }
  }

  TestEmulator* emulator = nullptr;

 private:
  using Steps = std::list<std::function<bool()>>;
  struct Task final : EclTask {
    Task(Steps& steps, Steps::iterator place) : steps_(steps), place_(place) {}
    ~Task() override { steps_.erase(place_); }
    Steps& steps_;
    Steps::iterator place_;
  };

  Steps steps_;
  std::uint32_t clients_ = 0;
};
TestSystem the_system;

/// An emulator with one 3270 session.
struct EclHost : TestEmulator {
  EclHost() : session(add(TestSession::make_3270('A'))) { the_system.emulator = this; }
  TestSession& session;
};

/// Return the number of the error that a function throws, or 0.
template <typename Function>
int error_of(Function function) {
  try {
    function();
  } catch (const ECLErr& error) {
    CHECK(error.GetMsgText()[0] != 0);
    return error.GetMsgNumber();
  }
  return 0;
}

/// Gets all events and writes their names.
struct Log : ECLCommNotify, ECLStartNotify, ECLKeyNotify, ECLOIANotify, ECLPSNotify, ECLRecoNotify {
  void NotifyEvent(ECLConnection* from, BOOL on) override { text += std::string("comm ") + from->GetName() + (on ? " on;" : " off;"); }
  void NotifyStop(ECLConnection*, int) override { text += "comm stop;"; }
  void NotifyEvent(ECLConnMgr*, long handle, BOOL on) override {
    text += std::string("session ") + ECLBase::ConvertHandle2ShortName(handle) + (on ? " on;" : " off;");
  }
  void NotifyStop(ECLConnMgr*, int) override { text += "session stop;"; }
  int NotifyEvent(ECLPS*, const char type[2], const char* const key) override {
    text += std::string(type) + " " + key + ";";
    return std::string(key) == "x";
  }
  void NotifyEvent(ECLOIA*) override { text += "line;"; }
  void NotifyEvent(ECLPS*) override { text += "screen;"; }
  void NotifyStop(ECLPS*, int) override { text += "stop;"; }
  void NotifyEvent(ECLPS* space, ECLScreenDesc*) override { text += std::string("found ") + space->GetName() + ";"; }
  void NotifyStop(ECLPS*, ECLScreenDesc*) override { text += "found stop;"; }

  /// Return the events and forget them.
  std::string take() {
    the_system.run();
    return std::exchange(text, {});
  }
  std::string text;
};

/// Gets the part of the screen that changed.
struct Listener : ECLPSListener {
  void NotifyEvent(ECLPSEvent* event) override {
    text += std::to_string(event->GetType()) + ":" + std::to_string(event->GetStartRow()) + "," + std::to_string(event->GetStartCol()) +
            "-" + std::to_string(event->GetEndRow()) + "," + std::to_string(event->GetEndCol()) + ";";
  }
  void NotifyError(ECLPS*, ECLErr) override { text += "error;"; }
  void NotifyStop(ECLPS*, int) override { text += "stop;"; }
  std::string text;
};

}  // namespace

EclSystem& EclSystem::get() { return the_system; }

TEST(the_classes_know_the_sessions) {
  EclHost host;
  host.add(TestSession::make_3270('C')).permit(false);
  ECLConnMgr manager;
  ECLConnList& list = *manager.GetConnList();
  CHECK_EQ(list.GetCount(), 1u);
  CHECK_EQ(list.GetFirstConnection()->GetName(), 'A');
  CHECK(list.GetNextConnection(list.GetFirstConnection()) == nullptr);
  CHECK(list.FindConnection('a') == list.GetFirstConnection());
  CHECK(list.FindConnection(static_cast<long>('B')) == nullptr);

  ECLConnection one('A');
  char name[TYPE_MAXSTRLEN];
  ECLBase::ConvertTypeToString(one.GetConnType(), name);
  CHECK(std::string(name) == "3270 DISPLAY");
  CHECK(one.IsReady());
  CHECK_EQ(one.GetCodePage(), 37u);
  CHECK(!one.IsDBCSHost());
  one.StopCommunication();
  CHECK(one.IsStarted() && !one.IsCommStarted() && !one.IsReady());
  CHECK_EQ(error_of([] { ECLPS('B'); }), static_cast<int>(ERRMAJ_INVALID_SESSION));
  host.remove('A');
  CHECK(!one.IsStarted());
  list.Refresh();
  CHECK(list.GetFirstConnection() == nullptr);
}

TEST(the_classes_read_the_screen) {
  EclHost host;
  ECLPS space('A');
  ULONG row = 0, column = 0;
  CHECK_EQ(space.GetSize(), 1920u);
  space.GetCursorPos(&row, &column);
  CHECK(row == 1 && column == 8);
  CHECK_EQ(space.SearchText("PASS"), 82u);
  CHECK_EQ(space.SearchText("pass"), 0u);
  CHECK_EQ(space.SearchText("pass", SrchBackward, TRUE), 82u);
  CHECK_EQ(space.SearchText("PASS", 2, 3), 0u);
  CHECK_EQ(space.ConvertRowColToPos(2, 2), 82u);

  char text[1921];
  CHECK_EQ(space.GetScreen(text, sizeof text), 1920u);
  CHECK_EQ(text[1920], '\0');
  CHECK_EQ(space.GetScreen(text, 5, 1, 2, 80), 4u);
  CHECK(std::string(text) == "USER");
  CHECK_EQ(space.GetScreenRect(text, sizeof text, 2, 5, 1, 2), 8u);
  CHECK(std::string(text, 8) == "USERPASS");
  CHECK_EQ(space.GetScreenRect(text, 7, 1, 2, 2, 5), 0u);
  CHECK_EQ(space.GetScreen(text, 1, 1, 1, FieldPlane), 1u);
  CHECK_EQ(text[0] & 0x20, 0x20);
  CHECK_EQ(space.GetScreen(text, 2, 8, 2, RawTextPlane), 2u);
  CHECK_EQ(text[0], '\0');
  CHECK_EQ(error_of([&] { space.GetScreen(text, 9, 1919, 3); }), static_cast<int>(ECL_BAD_POSITION));
  CHECK_EQ(error_of([&] { space.SetCursorPos(999, 999); }), static_cast<int>(ECL_BAD_POSITION));
}

TEST(the_classes_use_the_fields) {
  EclHost host;
  ECLPS space('A');
  ECLFieldList* const list = space.GetFieldList();
  CHECK(list->GetFirstField() == nullptr);
  list->Refresh();
  ECLField* const user = list->GetFirstField(GetUnprotected);
  CHECK_EQ(user->GetStart(), 8u);
  CHECK_EQ(user->GetLength(), 22u);
  CHECK(user->IsDisplay() && !user->IsModified());
  ECLField* const password = list->GetNextField(user, GetUnprotected);
  CHECK(!password->IsDisplay());
  CHECK(list->GetNextField(password, GetUnprotected) == nullptr);
  CHECK(list->FindField(2, 10) == password);
  CHECK(list->FindField("PASS") == list->FindField(82));

  *user = "abcdef";
  *user = 42;
  ECLField copy;
  list->Refresh();
  copy = *list->FindField(8);
  char text[30];
  CHECK_EQ(copy.GetScreen(text, sizeof text), 22u);
  CHECK(std::string(text) == "42" + std::string(20, ' '));
  CHECK_EQ(error_of([&] { copy.SetText("no"); }), static_cast<int>(ECL_BAD_PARAMETER));
  // A field gets only the text of a different one, and the text ends with
  // the field.
  *list->FindField(2, 10) = copy;
  CHECK_EQ(space.GetCursorPos(), 8u);
  CHECK_EQ(error_of([&] { list->FindField(82)->SetText("no"); }), 5);
}

TEST(the_classes_type_and_wait) {
  EclHost host;
  host.session.screens = {"f5 c3 11 40 40 1d 60 \"READY\""};
  ECLSession session('A');
  ECLPS& space = *session.GetPS();
  CHECK_EQ(static_cast<int>(session.GetOIA()->InputInhibited()), static_cast<int>(NotInhibited));
  CHECK(session.GetOIA()->IsAlphanumeric());
  space.SendKeys("me[tab]", 1, 8);
  CHECK(space.WaitForCursor(2, 8, 1000));
  CHECK(space.WaitForCursor(-23, -73, 1000));
  ECLScreenDesc screen;
  screen.AddString("READY", 1, 2);
  screen.AddOIAInhibitStatus(NOTINHIBITED);
  CHECK(!ECLScreenReco::IsMatch(&space, &screen));
  CHECK(!space.WaitForScreen(&screen, 50));
  space.SendKeys("[enter]");
  CHECK(space.WaitForScreen(&screen, 1000));
  CHECK(space.WaitForString("READY"));
  CHECK(!space.WaitForString("ready", 0, 0, 50));
  CHECK(space.WaitWhileStringInRect("READY", 2, 1, 24, 80, 1000));
  CHECK(space.WaitForAttrib(1, 1, 0x20, 0x20, FieldPlane, 1000));
  CHECK(session.GetOIA()->WaitForSystemAvailable(1000));
  CHECK(!session.GetOIA()->WaitForTransition(0xff, 50));

  host.session.transfer_state = {ApiProgress::State::Complete, 5, "TRANS03 complete"};
  CHECK_EQ(session.GetXfer()->SendFile("C:\\a.txt", "A TEXT", "(ASCII CRLF"), 3);
  session.GetWinMetrics()->SetWindowRect(10, 20, 110, 220);
  long box[4];
  session.GetWinMetrics()->GetWindowRect(box, box + 1, box + 2, box + 3);
  CHECK(box[0] == 10 && box[1] == 20 && box[2] == 110 && box[3] == 220);
}

TEST(the_classes_send_events) {
  EclHost host;
  Log log;
  Listener all, user;
  {
    ECLPS space('A');
    space.RegisterCommEvent(&log);
    CHECK(log.take() == "comm A on;");
    CHECK_EQ(error_of([&] { space.RegisterCommEvent(&log); }), static_cast<int>(ECL_IN_USE));
    space.RegisterKeyEvent(&log);
    CHECK(host.service.take_key(host.session, 'x'));
    CHECK(host.service.take_key(host.session, 'y'));
    CHECK(host.service.take_key(host.session, api_key(Key::Tab)));
    CHECK(log.take() == "A x;A y;M [tab];");
    char typed[3];
    space.GetScreen(typed, 3, 8, 2);
    CHECK(std::string(typed) == "y ");
    space.UnregisterKeyEvent(&log);
    CHECK(log.take() == "stop;");

    space.RegisterPSEvent(&log);
    space.RegisterPSEvent(&all);
    space.RegisterPSEvent(&user, USER_EVENTS);
    space.SetText("zz", 1, 9);
    host.service.changed(host.session, false);
    CHECK(log.take() == "screen;");
    CHECK(all.text == "1:1,9-1,10;");
    CHECK(user.text == all.text);
    host.session.show("f1 c2 11 40 c9 \"a\"");
    host.service.changed(host.session, true);
    CHECK(log.take() == "screen;");
    CHECK_EQ(all.text, std::string("1:1,9-1,10;2:1,10-1,10;"));
    CHECK(user.text == "1:1,9-1,10;");
  }
  // The end of an object is the end of its events.
  CHECK(log.take() == "stop;comm stop;");

  ECLConnMgr manager;
  manager.RegisterStartEvent(&log);
  host.add(TestSession::make_3270('B'));
  CHECK(log.take() == "session B on;");
  host.remove('B');
  CHECK(log.take() == "session B off;");
  manager.UnregisterStartEvent(&log);
  CHECK(log.take() == "session stop;");
}

TEST(the_classes_find_screens) {
  EclHost host;
  Log log;
  ECLPS space('A');
  ECLScreenDesc screen;
  screen.AddString("READY");
  ECLScreenReco finder;
  finder.AddPS(&space);
  finder.RegisterScreen(&screen, &log);
  CHECK(log.take().empty());
  host.session.show("f5 c3 11 40 40 1d 60 \"READY\"");
  CHECK(log.take() == "found A;");
  CHECK(log.take().empty());
  host.remove('A');
  CHECK(log.take() == "found stop;");
  finder.RemovePS(&space);
  CHECK(log.take().empty());
}
