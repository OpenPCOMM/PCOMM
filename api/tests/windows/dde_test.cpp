// SPDX-License-Identifier: AGPL-3.0-only
//
// Tests the DDE conversations with the program and with the host of
// tools/host-files.py.
//
//   dde_test PROFILE
//
// Use tools/interface-smoke.sh to start it. The first client uses the
// messages of Windows, and the second one uses the library DDEML.
#include <windows.h>

#include <dde.h>
#include <ddeml.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>

#include "pcsapi.h"

namespace {

int failures = 0;

/// Show an error if a value is not correct.
#define CHECK_EQ(actual, expected) check(__LINE__, #actual, actual, expected)
void check(int line, const char* text, const std::string& actual, const std::string& expected) {
  if (actual != expected) {
    std::printf("line %d: %s is \"%s\", not \"%s\"\n", line, text, actual.c_str(), expected.c_str());
    ++failures;
  }
}
void check(int line, const char* text, long long actual, long long expected) {
  check(line, text, std::to_string(actual), std::to_string(expected));
}

/// Do the messages of this thread until a condition is true.
/// @return False after 10 seconds.
bool wait(const std::function<bool()>& done) {
  const DWORD start = GetTickCount();
  while (!done()) {
    if (GetTickCount() - start > 10000) {
      return false;
    }
    MSG message;
    if (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
      DispatchMessageA(&message);
    } else {
      Sleep(5);
    }
  }
  return true;
}

/// A conversation that uses the messages of Windows, as the manual shows.
class Client {
 public:
  /// Look for a conversation. An empty text accepts each name.
  Client(const std::string& application, const std::string& topic) {
    WNDCLASSA type{};
    type.lpfnWndProc = window_proc;
    type.hInstance = GetModuleHandleA(nullptr);
    type.lpszClassName = "OpenPCOMM.DdeTest";
    RegisterClassA(&type);
    window_ = CreateWindowExA(0, type.lpszClassName, "", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
    SetWindowLongPtrA(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    const ATOM first = application.empty() ? ATOM{0} : GlobalAddAtomA(application.c_str());
    const ATOM second = topic.empty() ? ATOM{0} : GlobalAddAtomA(topic.c_str());
    SendMessageA(HWND_BROADCAST, WM_DDE_INITIATE, reinterpret_cast<WPARAM>(window_), MAKELPARAM(first, second));
    GlobalDeleteAtom(first);
    GlobalDeleteAtom(second);
  }
  ~Client() {
    if (server_ != nullptr && !ended_) {
      PostMessageA(server_, WM_DDE_TERMINATE, reinterpret_cast<WPARAM>(window_), 0);
      CHECK_EQ(wait([this] { return ended_; }), true);
    }
    DestroyWindow(window_);
  }
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  bool connected() const { return server_ != nullptr; }
  bool ended() const { return ended_; }
  /// Return the names of the topics that answered.
  const std::string& topics() const { return topics_; }

  /// Get data.
  /// @return The data, or `code` and a number.
  std::string request(const std::string& item, int format = CF_TEXT) {
    answered_ = false;
    PostMessageA(server_, WM_DDE_REQUEST, reinterpret_cast<WPARAM>(window_), MAKELPARAM(format, GlobalAddAtomA(item.c_str())));
    return wait([this] { return answered_; }) ? status_ < 0 ? data_ : "code " + std::to_string(status_) : "no answer";
  }
  /// Return the data to its first null.
  std::string text(const std::string& item) { return request(item).c_str(); }
  /// Send data.
  /// @return The word of the answer.
  int poke(const std::string& item, const std::string& data, int format = CF_TEXT) {
    const HGLOBAL memory = make(1 << 13, format, data);
    return send(WM_DDE_POKE, memory, item, [&](int status) {
      if ((status & 0x8000) == 0) {
        GlobalFree(memory);
      }
    });
  }
  int advise(const std::string& item, int format = CF_TEXT) {
    const HGLOBAL memory = make(1 << 15, format, {});
    return send(WM_DDE_ADVISE, memory, item, [&](int status) {
      if ((status & 0x8000) == 0) {
        GlobalFree(memory);
      }
    });
  }
  int unadvise(const std::string& item) {
    answered_ = false;
    PostMessageA(server_, WM_DDE_UNADVISE, reinterpret_cast<WPARAM>(window_), MAKELPARAM(0, GlobalAddAtomA(item.c_str())));
    return wait([this] { return answered_; }) ? status_ : -2;
  }
  int execute(const std::string& command) {
    answered_ = false;
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, command.size() + 1);
    std::memcpy(GlobalLock(memory), command.c_str(), command.size() + 1);
    GlobalUnlock(memory);
    PostMessageA(server_, WM_DDE_EXECUTE, reinterpret_cast<WPARAM>(window_), reinterpret_cast<LPARAM>(memory));
    const int status = wait([this] { return answered_; }) ? status_ : -2;
    GlobalFree(memory);
    return status;
  }
  /// Wait for the data of a link and answer it.
  /// @param answers  False if the test answers later.
  std::string notice(bool answers = true) {
    if (!wait([this] { return has_notice_; })) {
      return "no data";
    }
    has_notice_ = false;
    if (answers) {
      answer();
    }
    return notice_;
  }
  void answer() {
    PostMessageA(server_, WM_DDE_ACK, reinterpret_cast<WPARAM>(window_), PackDDElParam(WM_DDE_ACK, 0x8000, notice_item_));
  }

 private:
  static HGLOBAL make(WORD flags, int format, const std::string& data) {
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, 4 + data.size() + 1);
    auto* const bytes = static_cast<char*>(GlobalLock(memory));
    const WORD header[] = {flags, static_cast<WORD>(format)};
    std::memcpy(bytes, header, sizeof header);
    std::memcpy(bytes + sizeof header, data.c_str(), data.size() + 1);
    GlobalUnlock(memory);
    return memory;
  }
  int send(UINT message, HGLOBAL memory, const std::string& item, const std::function<void(int)>& use) {
    answered_ = false;
    PostMessageA(server_, message, reinterpret_cast<WPARAM>(window_),
                 PackDDElParam(message, reinterpret_cast<UINT_PTR>(memory), GlobalAddAtomA(item.c_str())));
    const int status = wait([this] { return answered_; }) ? status_ : -2;
    use(status);
    return status;
  }
  static std::string name_of(UINT_PTR atom) {
    char text[256] = "";
    GlobalGetAtomNameA(static_cast<ATOM>(atom), text, sizeof text);
    return text;
  }
  void on_data(LPARAM parameter) {
    UINT_PTR memory = 0, item = 0;
    UnpackDDElParam(WM_DDE_DATA, parameter, &memory, &item);
    FreeDDElParam(WM_DDE_DATA, parameter);
    const auto handle = reinterpret_cast<HGLOBAL>(memory);
    const auto* const bytes = static_cast<const char*>(GlobalLock(handle));
    const WORD flags = *reinterpret_cast<const WORD*>(bytes);
    const std::string data(bytes + 4, GlobalSize(handle) - 4);
    GlobalUnlock(handle);
    if ((flags & 1 << 13) != 0) {
      GlobalFree(handle);
    }
    if ((flags & 1 << 12) != 0) {
      data_ = data;
      status_ = -1;
      answered_ = true;
      GlobalDeleteAtom(static_cast<ATOM>(item));
    } else {
      notice_ = data;
      notice_item_ = item;  // The answer uses the atom again.
      has_notice_ = true;
    }
  }
  void on_answer(WPARAM window, LPARAM parameter) {
    if (!started_) {
      // The answer to the first message has two atoms.
      topics_ += name_of(HIWORD(parameter)) + ";";
      GlobalDeleteAtom(LOWORD(parameter));
      GlobalDeleteAtom(HIWORD(parameter));
      server_ = server_ == nullptr ? reinterpret_cast<HWND>(window) : server_;
      return;
    }
    UINT_PTR status = 0, item = 0;
    UnpackDDElParam(WM_DDE_ACK, parameter, &status, &item);
    FreeDDElParam(WM_DDE_ACK, parameter);
    if (item < 0x10000 && item >= 0xc000) {
      GlobalDeleteAtom(static_cast<ATOM>(item));
    }
    status_ = static_cast<int>(status);
    answered_ = true;
  }
  static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* const self = reinterpret_cast<Client*>(GetWindowLongPtrA(window, GWLP_USERDATA));
    if (self != nullptr && message == WM_DDE_ACK) {
      self->on_answer(wparam, lparam);
    } else if (self != nullptr && message == WM_DDE_DATA) {
      self->on_data(lparam);
    } else if (self != nullptr && message == WM_DDE_TERMINATE) {
      if (reinterpret_cast<HWND>(wparam) == self->server_) {
        self->ended_ = true;
      }
    } else {
      return DefWindowProcA(window, message, wparam, lparam);
    }
    return 0;
  }

 public:
  /// Accept the other messages. Call it after the constructor.
  Client& start() {
    started_ = true;
    return *this;
  }

 private:
  HWND window_ = nullptr, server_ = nullptr;
  bool started_ = false, answered_ = false, ended_ = false, has_notice_ = false;
  int status_ = 0;
  std::string topics_, data_, notice_;
  UINT_PTR notice_item_ = 0;
};

constexpr int kGood = 0x8000;

/// Return numbers of two bytes as data.
std::string words(std::initializer_list<int> numbers) {
  std::string out;
  for (const int number : numbers) {
    out += static_cast<char>(number);
    out += static_cast<char>(number >> 8);
  }
  return out;
}
int word_at(const std::string& data, std::size_t at) {
  return static_cast<unsigned char>(data[at]) | static_cast<unsigned char>(data[at + 1]) << 8;
}

void test_names() {
  CHECK_EQ(Client("IBM327032", "").topics(), "System;SessionA;");
  CHECK_EQ(Client("", "SessionA").topics(), "SessionA;");
  CHECK_EQ(Client("IBM3270", "system").topics(), "system;");
  CHECK_EQ(Client("IBM327032", "SessionB").connected(), false);
  CHECK_EQ(Client("IBM32", "System").connected(), false);
  Client system("IBM327032", "System");
  system.start();
  CHECK_EQ(system.text("Topics"), "System\tSessionA");
  CHECK_EQ(system.request("PS"), "code 9");
  CHECK_EQ(system.request("Topics", CF_BITMAP), "code 6");
}

void test_session(HWND window) {
  Client session("IBM327032", "SessionA");
  session.start();
  // Only one program can use the session.
  CHECK_EQ(Client("IBM327032", "SessionA").connected(), false);
  CHECK_EQ(Client("IBM327032", "SessA_links").connected(), true);

  CHECK_EQ(session.execute("[WAIT(\"10 sec until \"\"READY\"\"\")]"), kGood);
  CHECK_EQ(session.text("PS").find("READY") != std::string::npos, true);
  // The wait ends after its time without an error.
  CHECK_EQ(session.execute("[WAIT(\"1 sec until \"\"NOT THERE\"\"\")]"), kGood);
  CHECK_EQ(session.execute("[WAIT(\"1 cows\")]"), 9);

  // A link for the screen, and keys that change it.
  CHECK_EQ(session.advise("PS"), kGood);
  CHECK_EQ(session.advise("PS"), 1);
  CHECK_EQ(session.execute("[SENDKEY(\"hello\")]"), kGood);
  CHECK_EQ(session.notice().find("hello") != std::string::npos, true);
  CHECK_EQ(session.unadvise("PS"), kGood);
  CHECK_EQ(session.unadvise("PS"), 1);
  CHECK_EQ(session.execute("[SENDKEY(erase eof)]") == 0, false);
  CHECK_EQ(session.poke("NOTHING", "x"), 9);

  // The window.
  CHECK_EQ(session.execute("[WINDOW(HIDE)]"), kGood);
  CHECK_EQ(IsWindowVisible(window), FALSE);
  CHECK_EQ(session.execute("[WINDOW(SHOW)]"), kGood);
  CHECK_EQ(IsWindowVisible(window), TRUE);

  // The clicks go to the program.
  CHECK_EQ(session.advise("MOUSE"), kGood);
  constexpr int kView = 0xe900;  // The identifier of the first view in MFC.
  const HWND view = GetDlgItem(window, kView);
  RECT area;
  GetClientRect(view, &area);
  PostMessageA(view, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(area.right / 2, area.bottom / 2));
  PostMessageA(view, WM_LBUTTONUP, 0, MAKELPARAM(area.right / 2, area.bottom / 2));
  const std::string click = session.notice();
  std::printf("  Click: %s\n", click.c_str());
  CHECK_EQ(click.find("No data") != std::string::npos || click.empty(), false);
  CHECK_EQ(session.unadvise("MOUSE"), kGood);
}

void test_menu(HWND window) {
  constexpr int kAppend = 0x100, kGrayed = 1;
  const HMENU bar = GetMenu(window);
  // Wine cannot read the menus of a different program.
  const int count = GetMenuItemCount(bar);
  const bool can_read = count > 0;
  const UINT first_command = 33100;  // ID_PROGRAM_MENU_FIRST of the emulator.
  {
    Client menu("IBM327032", "3270MenuSA");
    menu.start();
    CHECK_EQ(Client("IBM327032", "3270MenuSA").connected(), false);
    const std::string popup = menu.request("CREATEMENU", CF_DSPTEXT);
    CHECK_EQ(menu.poke("CHANGEMENU", words({0, 0}) + popup.substr(0, 4) + words({0, kAppend, 0}) + "Orders", CF_DSPTEXT), kGood);
    CHECK_EQ(menu.poke("CHANGEMENU", popup.substr(0, 4) + words({500, 0, 0, kAppend, 0}) + "Send", CF_DSPTEXT), kGood);
    CHECK_EQ(menu.poke("CHANGEMENU", popup.substr(0, 4) + words({501, 0, 0, kAppend, kGrayed}) + "Receive", CF_DSPTEXT), kGood);
    // The program cannot delete a menu of the emulator.
    CHECK_EQ(menu.poke("CHANGEMENU", words({0, 0, 0, 0, 0, 0x200, 0x400}), CF_DSPTEXT), 1);
    if (can_read) {
      CHECK_EQ(GetMenuItemCount(bar), count + 1);
      const HMENU added = GetSubMenu(bar, count);
      CHECK_EQ(GetMenuItemCount(added), 2);
      SendMessageA(window, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(added), count);
      CHECK_EQ(GetMenuState(added, 0, MF_BYPOSITION), 0);
      CHECK_EQ(GetMenuState(added, 1, MF_BYPOSITION), MF_GRAYED);
      CHECK_EQ(GetMenuItemID(added, 0), first_command);
    }

    CHECK_EQ(menu.advise("SELECTMENU", CF_DSPTEXT), kGood);
    PostMessageA(window, WM_COMMAND, first_command, 0);
    CHECK_EQ(word_at(menu.notice(false), 0), 500);
    CHECK_EQ(IsWindowEnabled(window), FALSE);
    menu.answer();
    CHECK_EQ(wait([&] { return IsWindowEnabled(window) != FALSE; }), true);
  }
  CHECK_EQ(wait([&] { return GetMenuItemCount(bar) == count; }), true);
}

/// The function for the events of DDEML. A client does not need them.
HDDEDATA CALLBACK on_event(UINT, UINT, HCONV, HSZ, HSZ, HDDEDATA, ULONG_PTR, ULONG_PTR) { return nullptr; }

/// Use the library DDEML, as Office does.
void test_library() {
  DWORD instance = 0;
  CHECK_EQ(DdeInitializeA(&instance, on_event, APPCMD_CLIENTONLY, 0), DMLERR_NO_ERROR);
  const auto name = [&](const char* text) { return DdeCreateStringHandleA(instance, text, CP_WINANSI); };
  const HCONV conversation = DdeConnect(instance, name("IBM327032"), name("SessionA"), nullptr);
  CHECK_EQ(conversation != nullptr, true);
  const auto ask = [&](const char* item) -> std::string {
    const HDDEDATA data = DdeClientTransaction(nullptr, 0, conversation, name(item), CF_TEXT, XTYP_REQUEST, 5000, nullptr);
    if (data == nullptr) {
      return "error";
    }
    std::string out(DdeGetData(data, nullptr, 0, 0), '\0');
    DdeGetData(data, reinterpret_cast<BYTE*>(out.data()), static_cast<DWORD>(out.size()), 0);
    DdeFreeDataHandle(data);
    return out.c_str();
  };
  CHECK_EQ(ask("PS").find("READY") != std::string::npos, true);
  CHECK_EQ(ask("NOTHING"), "error");
  char command[] = "[SENDKEY(home,\"time\",enter)]";
  CHECK_EQ(DdeClientTransaction(reinterpret_cast<BYTE*>(command), sizeof command, conversation, nullptr, 0, XTYP_EXECUTE,
                                5000, nullptr) != nullptr, true);
  DdeDisconnect(conversation);
  DdeUninitialize(instance);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("dde_test PROFILE\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  CHECK_EQ(pcsStartSession(argv[1], 'A', PCS_SHOW), PCS_SUCCESSFUL);
  for (int i = 0; i < 200 && (pcsQueryEmulatorStatus('A') & PCS_SESSION_ONLINE) == 0; ++i) {
    Sleep(50);
  }
  std::printf("The names\n");
  test_names();
  HWND window = nullptr;
  {
    Client status("IBM327032", "SessionA");
    const std::string text = status.start().text("SSTAT");
    window = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(std::strtoull(text.substr(text.rfind('\t') + 1).c_str(), nullptr, 16)));
    CHECK_EQ(IsWindow(window), TRUE);
  }
  std::printf("A session\n");
  test_session(window);
  std::printf("A menu\n");
  test_menu(window);
  std::printf("DDEML\n");
  test_library();
  std::printf("The end of the session\n");
  {
    Client session("IBM327032", "SessionA");
    session.start();
    CHECK_EQ(pcsStopSession('A', PCS_NOSAVE_ON_EXIT), TRUE);
    CHECK_EQ(wait([&] { return session.ended(); }), true);
  }
  std::printf("%d failed checks\n", failures);
  return failures != 0 ? 1 : 0;
}
