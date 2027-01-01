// SPDX-License-Identifier: AGPL-3.0-only
// WHLAPI32.DLL: the WinHLLAPI interface, versions 1.0 and 1.1. It adds
// functions that do not wait, and functions that handle messages while the
// program waits.
#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

#include "../sdk/whllapi.h"
#include "windows_hllapi.h"

using namespace openpcomm;

namespace {

enum Function : WORD {
  kWait = 4, kPause = 18, kStartUpdates = 23, kStopUpdates = 25, kStartClose = 41, kStopClose = 43, kStartKeys = 50,
  kGetKey = 51, kStopKeys = 53, kSendFile = 90, kReceiveFile = 91,
};

/// Do the messages of the program, as the usual blocking hook.
/// @return False for the message WM_QUIT.
BOOL CALLBACK default_hook() {
  MSG message;
  if (!PeekMessageA(&message, nullptr, 0, 0, PM_NOREMOVE)) {
    return TRUE;
  }
  if (message.message == WM_QUIT) {
    return FALSE;
  }
  PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE);
  TranslateMessage(&message);
  DispatchMessageA(&message);
  return TRUE;
}

/// Calls the blocking hook while a function waits.
class BlockingSystem : public WindowsHllapi {
 public:
  void sleep(std::chrono::milliseconds time) override {
    const DWORD start = GetTickCount();
    do {
      if (blocking && !hook()) {
        canceled = true;
      }
      if (blocking && !canceled) {
        // A message ends the pause.
        const DWORD passed = GetTickCount() - start;
        const DWORD length = static_cast<DWORD>(time.count());
        MsgWaitForMultipleObjects(0, nullptr, FALSE, passed < length ? length - passed : 0, QS_ALLINPUT);
      }
    } while (blocking && !canceled && GetTickCount() - start < static_cast<DWORD>(time.count()));
    if (!blocking) {
      WindowsHllapi::sleep(time);
    }
  }
  bool stopped() override { return canceled; }

  using Hook = BOOL(CALLBACK*)();
  Hook hook = default_hook;
  bool blocking = false;
  bool canceled = false;
};

/// The state of one thread.
struct Thread : ThreadHllapi<BlockingSystem> {};

PerThread<Thread>& threads() {
  static auto& all = *new PerThread<Thread>;
  return all;
}

/// A function that operates while the program continues.
struct Task {
  WORD number = 0;
  WORD function = 0;
  char session = 0;
  DWORD thread = 0;  ///< The thread of the program, for a watch.
  std::atomic<bool> canceled{false};
  std::atomic<bool> done{false};
};

/// Sends the progress of a transfer and stops if the program cancels it.
class TaskSystem : public WindowsHllapi {
 public:
  explicit TaskSystem(Task& task) : task_(task) {}
  bool stopped() override { return task_.canceled; }
  void sleep(std::chrono::milliseconds time) override {
    if (on_pause) {
      on_pause();
    }
    WindowsHllapi::sleep(time);
  }
  std::function<void()> on_pause;

 private:
  Task& task_;
};

Lock tasks_lock;

/// Return all tasks. The list stays until the process ends.
std::vector<std::shared_ptr<Task>>& tasks() {
  static auto& all = *new std::vector<std::shared_ptr<Task>>;
  return all;
}

/// Make a task with a free number.
std::shared_ptr<Task> make_task(WORD function) {
  const Hold hold(tasks_lock);
  static WORD last = 0;
  auto& all = tasks();
  if (all.size() > 1000) {
    std::erase_if(all, [](const auto& item) { return item->done.load(); });
  }
  auto task = std::make_shared<Task>();
  last = last == 0x7fff ? 1 : last + 1;
  task->number = last;
  task->function = function;
  task->thread = GetCurrentThreadId();
  all.push_back(task);
  return task;
}

/// The values for the thread of a task.
struct Work {
  std::shared_ptr<Task> task;
  HWND window;
  std::string data;
  std::uint64_t client;
  TaskSystem system{*task};
  Hllapi hllapi{system, client, Hllapi::Layout::Standard};
};

UINT async_message() { return RegisterWindowMessageA("WinHLLAPIAsync"); }
UINT transfer_message() { return RegisterWindowMessageA("WinHLLAPIAsyncFileTransfer"); }

/// Do a task and tell the program.
DWORD WINAPI run_task(void* parameter) {
  const std::unique_ptr<Work> work(static_cast<Work*>(parameter));
  Task& task = *work->task;
  const bool transfer = task.function != kWait;
  int length = static_cast<int>(work->data.size()), code = 0;
  work->data.push_back('\0');
  ApiClient client(work->system, work->client);
  DWORD told = GetTickCount();
  if (transfer) {
    work->system.on_pause = [&] {
      constexpr DWORD kPeriod = 500;
      const char session = work->hllapi.transfer_session();
      if (session != 0 && GetTickCount() - told >= kPeriod) {
        told = GetTickCount();
        PostMessageA(work->window, transfer_message(), MAKEWORD(0, session),
                     static_cast<LPARAM>(client.progress(session).bytes));
      }
    };
  }
  work->hllapi.call(task.function, work->data.data(), length, code);
  const char session = work->hllapi.transfer_session();
  if (task.canceled) {
    code = WHLLCANCEL;
    if (session != 0) {
      client.send(ApiOperation::CancelTransfer, session);
    }
  }
  task.done = true;
  if (transfer) {
    PostMessageA(work->window, transfer_message(), MAKEWORD(1, session), code);
  } else {
    PostMessageA(work->window, async_message(), task.number, MAKELPARAM(task.function, code));
  }
  return 0;
}

/// Start a watch whose events are messages.
HANDLE start_watch(Thread& thread, HWND window, WORD* function, char* data, WORD* length, WORD* code) {
  const auto task = make_task(*function);
  ApiNotice notice;
  notice.kind = ApiNotice::Kind::Message;
  notice.window = reinterpret_cast<ULONG_PTR>(window);
  notice.message = async_message();
  notice.parameter = task->number;
  notice.function = *function;
  const char letter = data[0];
  task->session = letter == ' ' || letter == '\0' ? thread.hllapi.connected() : letter;
  thread.hllapi.set_notice(notice);
  thread.call(function, data, length, code);
  thread.hllapi.set_notice(std::nullopt);
  if (*code != WHLLOK) {
    task->done = true;
    return nullptr;
  }
  return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(task->number));
}

}  // namespace

void WINAPI WinHLLAPI(LPWORD function, LPSTR data, LPWORD length, LPWORD position) {
  Thread& thread = threads().get();
  if (thread.system.blocking) {
    *position = WHLLPSBUSY;  // The blocking hook called the function.
    return;
  }
  constexpr WORD kBlocking[] = {kWait, kPause, kGetKey, kSendFile, kReceiveFile};
  thread.system.blocking = std::ranges::count(kBlocking, *function) > 0;
  thread.system.canceled = false;
  thread.call(function, data, length, position);
  if (thread.system.canceled) {
    *position = static_cast<WORD>(WHLLCANCEL);
  }
  thread.system.blocking = thread.system.canceled = false;
}

HANDLE WINAPI WinHLLAPIAsync(HWND window, LPWORD function, LPSTR data, LPWORD length, LPWORD code) {
  Thread& thread = threads().get();
  switch (*function) {
    case kStartUpdates:
    case kStartClose:
    case kStartKeys: return start_watch(thread, window, function, data, length, code);
    case kWait:
      if (thread.hllapi.options().waiting == HllapiOptions::Waiting::None) {
        WinHLLAPI(function, data, length, code);
        return nullptr;
      }
      if (thread.hllapi.connected() == 0) {
        *code = WHLLNOTCONNECTED;
        return nullptr;
      }
      break;
    case kSendFile:
    case kReceiveFile: break;
    default: *code = WHLLPARAMETERERROR; return nullptr;
  }
  constexpr WORD kLongest = 255;
  const HllapiOptions& options = thread.hllapi.options();
  const std::size_t size = options.end_sign && *function != kWait
                               ? static_cast<std::size_t>(std::find(data, data + kLongest, options.end) - data) + 1
                               : *length;
  if (*function != kWait && (size == 0 || size > kLongest)) {
    *code = WHLLPARAMETERERROR;
    return nullptr;
  }
  const auto task = make_task(*function);
  auto* const work = new Work{task, window, *function == kWait ? std::string() : std::string(data, size),
                              client_number(GetCurrentThreadId())};
  work->hllapi.continue_from(thread.hllapi);
  DWORD number = 0;
  const HANDLE worker = CreateThread(nullptr, 0, run_task, work, 0, &number);
  if (worker == nullptr) {
    delete work;
    *code = WHLLSYSERROR;
    return nullptr;
  }
  CloseHandle(worker);
  *code = WHLLOK;
  return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(task->number));
}

int WINAPI WinHLLAPICancelAsyncRequest(HANDLE handle, WORD) {
  const auto number = static_cast<WORD>(reinterpret_cast<ULONG_PTR>(handle));
  std::shared_ptr<Task> task;
  {
    const Hold hold(tasks_lock);
    const auto found = std::ranges::find_if(tasks(), [number](const auto& item) { return item->number == number; });
    if (found == tasks().end()) {
      return WHLLINVALID;
    }
    task = *found;
  }
  if (task->done) {
    return WHLLALREADY;
  }
  task->canceled = true;
  if (task->session != 0) {
    // The function that stops a watch comes two or three numbers later.
    WORD function = task->function + (task->function == kStartKeys ? 3 : 2), length = 1, code = 0;
    threads().get().call(&function, &task->session, &length, &code);
    task->done = true;
  }
  return WHLLOK;
}

int WINAPI WinHLLAPIStartup(WORD version, LPWHLLAPIDATA data) {
  constexpr WORD kOld = MAKEWORD(1, 0), kNew = MAKEWORD(1, 1);
  if (version != kOld && version != kNew) {
    return WHLLVERNOTSUPPORTED;
  }
  data->wVersion = version;
  lstrcpyA(data->szDescription, "OpenPCOMM WinHLLAPI");
  return WHLLOK;
}

BOOL WINAPI WinHLLAPICleanup() {
  if (const auto thread = threads().take()) {
    thread->leave();
  }
  return TRUE;
}

BOOL WINAPI WinHLLAPIIsBlocking() { return threads().get().system.blocking; }

FARPROC WINAPI WinHLLAPISetBlockingHook(FARPROC hook) {
  BlockingSystem& system = threads().get().system;
  const auto old = std::exchange(system.hook, hook == nullptr ? default_hook : reinterpret_cast<BlockingSystem::Hook>(hook));
  return reinterpret_cast<FARPROC>(old);
}

BOOL WINAPI WinHLLAPIUnhookBlockingHook() {
  threads().get().system.hook = default_hook;
  return TRUE;
}

int WINAPI WinHLLAPICancelBlockingCall() {
  BlockingSystem& system = threads().get().system;
  if (!system.blocking) {
    return WHLLINVALID;
  }
  system.canceled = true;
  return WHLLOK;
}

/// End the connection of a thread that ends.
extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
  if (reason == DLL_THREAD_DETACH) {
    WinHLLAPICleanup();
  }
  return TRUE;
}
