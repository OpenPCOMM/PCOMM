// SPDX-License-Identifier: AGPL-3.0-only
// Tests the C++ host access classes with PCSECLVC.DLL and the emulator.
//
//   classes_test PROFILE
//
// Use tools/interface-smoke.sh to start it. The tests in ecl_test.cpp
// examine each function. This one examines the threads and the DLL.
#include <stdio.h>

#include "eclall.hpp"

static int failures = 0;

/// Show an error if a condition is not true.
#define CHECK(condition) Check(__LINE__, #condition, (condition) ? true : false)
static void Check(int line, const char* text, bool good) {
  if (!good) {
    printf("line %d: %s is not true\n", line, text);
    ++failures;
  }
}

/// Gets the events. They come from different threads.
class Events : public ECLPSNotify, public ECLStartNotify, public ECLRecoNotify {
 public:
  Events() : changes(0), starts(0), stops(0), found(0), space_(NULL) { InitializeCriticalSection(&lock_); }
  ~Events() { DeleteCriticalSection(&lock_); }

  void NotifyEvent(ECLPS* space) {
    Add(&changes);
    // A function for an event can use the session.
    if (space->SearchText("COMMAND ONE") != 0 && space_ == NULL) {
      space_ = space;
      space->SendKeys("[home]two[enter]");
    }
  }
  void NotifyStop(ECLPS*, int) { Add(&stops); }
  void NotifyEvent(ECLConnMgr*, long, BOOL) { Add(&starts); }
  void NotifyEvent(ECLPS*, ECLScreenDesc*) { Add(&found); }

  /// Wait until a number is large.
  static bool Wait(const LONG& number, LONG wanted) {
    for (int i = 0; i < 100 && number < wanted; ++i) {
      Sleep(50);
    }
    return number >= wanted;
  }

  LONG changes, starts, stops, found;

 private:
  void Add(LONG* number) {
    EnterCriticalSection(&lock_);
    ++*number;
    LeaveCriticalSection(&lock_);
  }
  CRITICAL_SECTION lock_;
  ECLPS* space_;
};

int main(int count, char** arguments) {
  char profile[MAX_PATH];
  if (count != 2 || GetFullPathNameA(arguments[1], MAX_PATH, profile, NULL) == 0) {
    return 2;
  }
  try {
    Events events;
    ECLConnMgr manager;
    CHECK(manager.GetConnList()->GetCount() == 0);
    manager.RegisterStartEvent(&events);
    manager.StartConnection((std::string("profile=\"") + profile + "\" connname=e winstate=min").c_str());
    CHECK(Events::Wait(events.starts, 1));
    bool refused = false;
    try {
      manager.StartConnection((std::string("profile=") + profile + " connname=e").c_str());
    } catch (const ECLErr& error) {
      refused = error.GetMsgText()[0] != 0;
    }
    CHECK(refused);

    {
      ECLSession session('E');
      ECLPS& space = *session.GetPS();
      CHECK(space.WaitForString("READY", 0, 0, 10000));
      ECLScreenDesc screen;
      screen.AddString("COMMAND TWO");
      ECLScreenReco finder;
      finder.AddPS(&space);
      finder.RegisterScreen(&screen, &events);
      space.RegisterPSEvent(&events);
      space.SendKeys("[home]one[enter]");
      CHECK(space.WaitForScreen(&screen, 10000));
      CHECK(Events::Wait(events.found, 1));
      CHECK(Events::Wait(events.changes, 2));
      space.UnregisterPSEvent(&events);
      CHECK(events.stops == 1);
      session.GetWinMetrics()->SetWindowTitle("C++ title");
      CHECK(strcmp(session.GetWinMetrics()->GetWindowTitle(), "C++ title") == 0);
      CHECK(session.GetOIA()->IsReady());
    }
    manager.StopConnection('E', "saveprofile=no");
    CHECK(Events::Wait(events.starts, 2));
  } catch (const ECLErr& error) {
    printf("%s\n", error.GetMsgText());
    ++failures;
  }
  printf("classes: %d errors\n", failures);
  return failures == 0 ? 0 : 1;
}
