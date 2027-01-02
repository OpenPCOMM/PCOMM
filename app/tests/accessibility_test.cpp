// SPDX-License-Identifier: AGPL-3.0-only
// Reads the windows of the program as a screen reader does.
//
//   accessibility_test PROFILE
//
// Use tools/interface-smoke.sh to start it. It needs openpcomm.exe in the
// same folder, and the host of tools/host-files.py.
#include <windows.h>

#include <oleacc.h>
#include <oleauto.h>

#include <cstdio>
#include <functional>
#include <string>

#include "../res/resource.h"

namespace {

int failures = 0;

/// Show an error if a condition is not true.
#define CHECK(condition) check(__LINE__, #condition, condition)
bool check(int line, const char* text, bool good) {
  if (!good) {
    std::printf("line %d: %s is not true\n", line, text);
    ++failures;
  }
  return good;
}

/// Wait until a condition is true.
/// @return False after 20 seconds.
bool wait_for(const std::function<bool()>& condition) {
  for (int i = 0; i < 200; ++i) {
    if (condition()) {
      return true;
    }
    MSG message;
    while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
      DispatchMessage(&message);
    }
    Sleep(100);
  }
  return false;
}

/// The accessible object of a window.
class Reader {
 public:
  explicit Reader(HWND window) {
    // A window of Windows also has an object, thus the type must be correct.
    AccessibleObjectFromWindow(window, static_cast<DWORD>(OBJID_CLIENT), IID_IAccessible, reinterpret_cast<void**>(&object_));
  }
  ~Reader() {
    if (object_ != nullptr) {
      object_->Release();
    }
  }
  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;

  long count() const {
    long out = 0;
    return object_ != nullptr && SUCCEEDED(object_->get_accChildCount(&out)) ? out : 0;
  }
  std::wstring name(long part) const { return text([&](BSTR* out) { return object_->get_accName(number(part), out); }); }
  std::wstring value() const { return text([&](BSTR* out) { return object_->get_accValue(number(0), out); }); }
  long role(long part) const { return value_of([&](VARIANT* out) { return object_->get_accRole(number(part), out); }); }
  long state(long part) const { return value_of([&](VARIANT* out) { return object_->get_accState(number(part), out); }); }
  long focus() const { return value_of([&](VARIANT* out) { return object_->get_accFocus(out); }); }
  bool press(long part) const { return object_->accDoDefaultAction(number(part)) == S_OK; }
  /// Return the part at the center of a part.
  long hit(long part) const {
    long left = 0, top = 0, width = 0, height = 0;
    object_->accLocation(&left, &top, &width, &height, number(part));
    return value_of([&](VARIANT* out) { return object_->accHitTest(left + width / 2, top + height / 2, out); });
  }
  /// Return the first part with a name, or 0.
  long find(const std::wstring& text) const {
    for (long i = 1; i <= count(); ++i) {
      if (name(i).find(text) != std::wstring::npos) {
        return i;
      }
    }
    return 0;
  }

 private:
  static VARIANT number(long value) {
    VARIANT out{};
    out.vt = VT_I4;
    out.lVal = value;
    return out;
  }
  template <typename Function>
  static std::wstring text(const Function& function) {
    BSTR text = nullptr;
    function(&text);
    std::wstring out = text == nullptr ? L"" : text;
    SysFreeString(text);
    return out;
  }
  template <typename Function>
  static long value_of(const Function& function) {
    VARIANT out{};
    function(&out);
    return out.vt == VT_I4 ? out.lVal : -1;
  }

  IAccessible* object_ = nullptr;
};

// The functions that Windows calls cannot be lambdas in a 32-bit program.

/// A text to look for in the titles, and the window that has it.
struct TitleSearch {
  const char* title;
  HWND found;
};

BOOL CALLBACK look_at_title(HWND window, LPARAM data) {
  auto& search = *reinterpret_cast<TitleSearch*>(data);
  char text[200] = "";
  GetWindowTextA(window, text, sizeof text);
  if (IsWindowVisible(window) != 0 && std::string(text).find(search.title) != std::string::npos) {
    search.found = window;
  }
  return static_cast<BOOL>(search.found == nullptr);
}

/// Return the window with a text in its title, or a null pointer.
HWND window_with(const char* title) {
  TitleSearch search{title, nullptr};
  EnumWindows(&look_at_title, reinterpret_cast<LPARAM>(&search));
  return search.found;
}

/// Look for the screen: it has 24 rows and the information area.
BOOL CALLBACK look_at_child(HWND window, LPARAM data) {
  HWND& found = *reinterpret_cast<HWND*>(data);
  char name[32] = "";
  GetClassNameA(window, name, sizeof name);
  if (std::string(name).find("Afx") == 0 && Reader(window).count() == 25) {
    found = window;
  }
  return static_cast<BOOL>(found == nullptr);
}

int changes = 0, moves = 0;
HWND watched = nullptr;

/// Count the events of the screen.
void CALLBACK count_event(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG, DWORD, DWORD) {
  if (window == watched && object == OBJID_CLIENT) {
    changes += event == EVENT_OBJECT_NAMECHANGE;
    moves += event == EVENT_OBJECT_FOCUS;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::puts("accessibility_test PROFILE");
    return 2;
  }
  CoInitialize(nullptr);
  std::string command = std::string("openpcomm.exe ") + argv[1];
  STARTUPINFOA start{};
  start.cb = sizeof start;
  PROCESS_INFORMATION process{};
  if (CreateProcessA(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &process) == 0) {
    std::puts("openpcomm.exe does not start");
    return 1;
  }

  HWND frame = nullptr, view = nullptr;
  const auto find_view = [&] {
    frame = window_with("Session ");
    view = nullptr;
    EnumChildWindows(frame, &look_at_child, reinterpret_cast<LPARAM>(&view));
    return frame != nullptr && view != nullptr;
  };
  if (CHECK(wait_for(find_view))) {
    const Reader screen(view);
    CHECK(wait_for([&] { return screen.find(L"READY") > 0; }));
    CHECK(screen.name(0).find(L"Session ") != std::wstring::npos);
    CHECK(screen.role(0) == ROLE_SYSTEM_CLIENT);
    const long row = screen.find(L"READY");
    CHECK(screen.role(row) == ROLE_SYSTEM_STATICTEXT);
    CHECK(screen.value().find(L"READY") != std::wstring::npos);
    CHECK(screen.hit(row) == row);

    SetForegroundWindow(frame);
    CHECK(wait_for([&] { return screen.focus() > 0; }));
    CHECK((screen.state(screen.focus()) & STATE_SYSTEM_FOCUSED) != 0);

    // The program tells about each change.
    watched = view;
    const HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_NAMECHANGE, nullptr, &count_event,
                                               process.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
    const long now = screen.focus();
    PostMessage(view, WM_CHAR, 'x', 1);
    CHECK(wait_for([&] { return changes > 0; }));
    CHECK(screen.name(now).find(L"x") != std::wstring::npos);
    PostMessage(view, WM_KEYDOWN, VK_DOWN, 0x01500001);
    CHECK(wait_for([&] { return moves > 0; }));
    CHECK(screen.focus() == now + 1);
    UnhookWinEvent(hook);

    // The parts of a picture are buttons that the keyboard and a screen
    // reader can press.
    PostMessage(frame, WM_COMMAND, ID_KEYPAD_SETUP, 0);
    HWND dialog = nullptr;
    if (CHECK(wait_for([&] { return (dialog = window_with("Popup Keypad Setup")) != nullptr; }))) {
      const HWND picture = GetDlgItem(dialog, IDC_KEYPAD_PICTURE);
      const Reader buttons(picture);
      CHECK(buttons.name(0) == L"Buttons");
      CHECK(buttons.count() > 4);
      CHECK(buttons.role(2) == ROLE_SYSTEM_PUSHBUTTON);
      CHECK(!buttons.name(2).empty());
      CHECK(buttons.press(2));
      CHECK((buttons.state(2) & STATE_SYSTEM_SELECTED) != 0);
      CHECK((buttons.state(1) & STATE_SYSTEM_SELECTED) == 0);
      SendMessage(picture, WM_KEYDOWN, VK_LEFT, 1);
      CHECK((buttons.state(1) & STATE_SYSTEM_SELECTED) != 0);
      SendMessage(picture, WM_KEYDOWN, VK_LEFT, 1);  // There is no button on this side.
      CHECK((buttons.state(1) & STATE_SYSTEM_SELECTED) != 0);
      SendMessage(dialog, WM_COMMAND, IDCANCEL, 0);
    }
    PostMessage(frame, WM_CLOSE, 0, 0);
  }
  if (WaitForSingleObject(process.hProcess, 5000) != WAIT_OBJECT_0) {
    TerminateProcess(process.hProcess, 1);
  }
  std::printf("accessibility: %d errors\n", failures);
  return failures == 0 ? 0 : 1;
}
