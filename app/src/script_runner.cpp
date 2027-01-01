// SPDX-License-Identifier: AGPL-3.0-only
#include "script_runner.h"

#include <utility>

#include "active_script.h"
#include "automation_server.h"
#include "language.h"
#include "text.h"

namespace openpcomm {

ScriptRunner::ScriptRunner(CWnd& window, UINT call, UINT ended, ScriptOwner& owner, char session)
    : window_(window), call_message_(call), ended_message_(ended), owner_(owner), letter_(session) {}

ScriptRunner::~ScriptRunner() { finish(); }

void ScriptRunner::start(Script script, std::string name) {
  finish();
  script_ = std::move(script);
  name_ = std::move(name);
  error_.clear();
  engine_ = script_.language == "LUA" ? nullptr : make_active_script(window_);
  handle_ = window_.m_hWnd;
  stopped_ = false;
  // The user permitted the other languages before the start.
  permits_files_ = engine_ ? std::optional(true) : std::nullopt;
  stop_event_.ResetEvent();
  thread_ = AfxBeginThread(start_thread, this, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED);
  if (thread_ == nullptr) {
    error_ = "Windows cannot start the script.";
    window_.PostMessage(ended_message_);
    return;
  }
  // The runner needs the handle after the thread ends.
  thread_->m_bAutoDelete = FALSE;
  thread_->ResumeThread();
}

UINT ScriptRunner::start_thread(void* runner) {
  static_cast<ScriptRunner*>(runner)->run();
  return 0;
}

/// Run the script. This is the function of the thread.
void ScriptRunner::run() {
  error_ = engine_ ? engine_->run(script_, *this) : run_lua(script_, *this);
  ::PostMessage(handle_, ended_message_, 0, 0);
}

void ScriptRunner::stop() {
  if (running()) {
    stopped_ = true;
    stop_event_.SetEvent();
    if (engine_) {
      engine_->interrupt();
    }
  }
}

void ScriptRunner::finish() {
  if (!running()) {
    return;
  }
  stop();
  // The thread can wait for an answer of this window, thus this thread must
  // look at the messages that others send.
  constexpr DWORD kTimeOut = 5000;
  const DWORD start = GetTickCount();
  HANDLE thread = thread_->m_hThread;
  while (MsgWaitForMultipleObjects(1, &thread, FALSE, 100, QS_SENDMESSAGE) != WAIT_OBJECT_0) {
    MSG message;
    PeekMessage(&message, nullptr, 0, 0, PM_NOREMOVE);
    if (GetTickCount() - start > kTimeOut) {
      // Only a script language with an error comes here. Its thread uses this
      // object, which the program deletes.
      TerminateThread(thread, 1);
      break;
    }
  }
  delete std::exchange(thread_, nullptr);
}

std::string ScriptRunner::ended() {
  if (!running()) {
    return {};
  }
  WaitForSingleObject(thread_->m_hThread, INFINITE);
  delete std::exchange(thread_, nullptr);
  return stopped_ ? std::string() : error_;
}

/// Do a function in the thread of the window.
/// @return False if the script must stop.
bool ScriptRunner::in_window(const std::function<void()>& use) {
  return !stopped_ && ::SendMessage(handle_, call_message_, 0, reinterpret_cast<LPARAM>(&use)) != 0;
}

LRESULT ScriptRunner::do_call(LPARAM parameter) {
  if (stopped_ || !running()) {
    return 0;
  }
  (*reinterpret_cast<const std::function<void()>*>(parameter))();
  return 1;
}

bool ScriptRunner::with_session(const std::function<void(Session&)>& use) {
  bool used = false;
  return in_window([&] {
    if (Session* session = owner_.script_session()) {
      use(*session);
      used = true;
    }
  }) && used;
}

std::optional<Bytes> ScriptRunner::call(const Bytes& request) {
  std::optional<Bytes> out;
  const auto wanted = from_bytes<ApiRequest>(request);
  in_window([&] { out = to_bytes(owner_.answer_script(*wanted)); });
  return out;
}

void ScriptRunner::sleep(std::chrono::milliseconds time) {
  WaitForSingleObject(stop_event_.m_hObject, static_cast<DWORD>(time.count()));
}

std::uint64_t ScriptRunner::new_client() { return next_client(); }

bool ScriptRunner::permits_files() {
  if (!permits_files_) {
    in_window([&] {
      permits_files_ =
          window_.MessageBox(tr("This script wants to start a session or to move files between this computer "
                                "and the host. Do you permit it?"),
                             utf8_to_window(name_), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
    });
  }
  return permits_files_.value_or(false);
}

void ScriptRunner::show_message(const std::string& text) {
  in_window([&] { window_.MessageBox(utf8_to_window(text), utf8_to_window(name_)); });
}

std::optional<std::string> ScriptRunner::ask(const std::string& prompt, bool hidden) {
  std::optional<std::string> out;
  in_window([&] { out = owner_.ask_script(prompt, hidden); });
  return out;
}

}  // namespace openpcomm
