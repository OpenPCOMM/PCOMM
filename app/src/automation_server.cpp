// SPDX-License-Identifier: AGPL-3.0-only
#include "automation_server.h"

#ifdef _WIN32

#include <atlcomcli.h>

#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "com_object.h"
#include "openpcomm/windows_channel.h"
#include "script_dispatch.h"
#include "text.h"

namespace openpcomm {

namespace {

std::atomic<bool> server_stops{false};
std::atomic<int> server_locks{0};

/// The program as the objects see it. Each thread can use it.
class AutomationHost final : public ScriptHost {
 public:
  std::optional<Bytes> call(const Bytes& request) override {
    if (server_stops) {
      return std::nullopt;
    }
    // A channel does one request at a time.
    std::unique_ptr<WindowsChannel> channel;
    {
      const std::lock_guard lock(mutex_);
      if (!channels_.empty()) {
        channel = std::move(channels_.back());
        channels_.pop_back();
      }
    }
    if (!channel) {
      channel = std::make_unique<WindowsChannel>();
    }
    auto out = channel->call(request);
    const std::lock_guard lock(mutex_);
    channels_.push_back(std::move(channel));
    return out;
  }
  void sleep(std::chrono::milliseconds time) override { Sleep(static_cast<DWORD>(time.count())); }
  Clock::time_point now() override { return Clock::now(); }
  bool stopped() override { return server_stops; }
  std::uint64_t new_client() override { return next_client(); }

 private:
  std::mutex mutex_;
  std::vector<std::unique_ptr<WindowsChannel>> channels_;
};

/// Return the host for all objects. The objects can live longer than the
/// server, thus the program does not delete it.
AutomationHost& automation_host() {
  static auto* const host = new AutomationHost;
  return *host;
}

/// Makes the objects of one class.
class ClassFactory final : public ComObject<IClassFactory> {
 public:
  explicit ClassFactory(std::string_view name) : name_(name) {}

  STDMETHODIMP CreateInstance(IUnknown* outer, REFIID id, void** out) override {
    *out = nullptr;
    if (outer != nullptr) {
      return CLASS_E_NOAGGREGATION;
    }
    CComPtr<IDispatch> object;
    object.Attach(make_dispatch(make_script_object(automation_host(), name_)));
    return object->QueryInterface(id, out);
  }
  STDMETHODIMP LockServer(BOOL lock) override {
    server_locks += lock ? 1 : -1;
    return S_OK;
  }

 private:
  std::string_view name_;
};

// ---------------------------------------------------------------------------
// The registry

/// A key of the registry for classes. This user gets the classes, thus the
/// program does not need more permissions. Windows 95 has only one list for
/// all users.
class ClassKey {
 public:
  /// @param view  0, or the flag for the keys of 32-bit or 64-bit programs.
  explicit ClassKey(REGSAM view = 0) : view_(view) {
    constexpr DWORD kOldWindows = 0x80000000;
    root_ = (GetVersion() & kOldWindows) != 0 ? HKEY_CLASSES_ROOT : HKEY_CURRENT_USER;
    folder_ = root_ == HKEY_CLASSES_ROOT ? _T("") : _T("Software\\Classes\\");
  }

  /// Write the default value of a key.
  void write(const CString& name, const CString& value) const {
    HKEY key = nullptr;
    if (RegCreateKeyEx(root_, folder_ + name, 0, nullptr, 0, KEY_WRITE | view_, nullptr, &key, nullptr) == ERROR_SUCCESS) {
      RegSetValueEx(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(static_cast<LPCTSTR>(value)),
                    static_cast<DWORD>((value.GetLength() + 1) * sizeof(TCHAR)));
      RegCloseKey(key);
    }
  }

 private:
  REGSAM view_;
  HKEY root_;
  CString folder_;
};

/// Return true if a different program has a name for a class. Then the name
/// stays with that program.
bool is_name_of_other(const CString& name, const GUID& id) {
  CLSID current;
  return SUCCEEDED(CLSIDFromProgID(to_wide(window_to_utf8(name)).c_str(), &current)) && current != id;
}

/// Register the type library for this user.
void register_types() {
  if (ITypeLib* const library = type_library()) {
    TCHAR text[MAX_PATH] = _T("");
    GetModuleFileName(nullptr, text, MAX_PATH);
    std::wstring path = to_wide(window_to_utf8(text));
    using Register = HRESULT WINAPI(ITypeLib*, OLECHAR*, OLECHAR*);
    // Windows Vista and later have a function for one user.
    const auto function = reinterpret_cast<Register*>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("oleaut32.dll"), "RegisterTypeLibForUser")));
    function != nullptr ? function(library, path.data(), nullptr) : RegisterTypeLib(library, path.data(), nullptr);
  }
}

/// Write all classes to the registry.
void register_classes() {
  TCHAR path[MAX_PATH] = _T("");
  GetModuleFileName(nullptr, path, MAX_PATH);
  const CString command = _T("\"") + CString(path) + _T("\" /api");
  for (const std::string_view class_name : script_class_names()) {
    const CString id = utf8_to_window(script_id(class_name, ScriptId::Class));
    const CString name = _T("PCOMM.") + utf8_to_window(std::string(class_name));
    GUID number;
    CLSIDFromString(to_wide(window_to_utf8(id)).c_str(), &number);
    if (!is_name_of_other(name, number)) {
      ClassKey().write(name + _T("\\CLSID"), id);
    }
    // A 32-bit and a 64-bit program can use the same server. Windows without
    // the two lists does not accept the flags.
    for (const REGSAM view : {REGSAM{0}, REGSAM{KEY_WOW64_32KEY}, REGSAM{KEY_WOW64_64KEY}}) {
      const ClassKey key(view);
      const CString folder = _T("CLSID\\") + id;
      key.write(folder, _T("OpenPCOMM ") + utf8_to_window(std::string(class_name)));
      key.write(folder + _T("\\LocalServer32"), command);
      key.write(folder + _T("\\ProgID"), name);
      key.write(folder + _T("\\TypeLib"), utf8_to_window(script_id({}, ScriptId::Class)));
    }
  }
  register_types();
}

}  // namespace

// ---------------------------------------------------------------------------
// The server

std::uint64_t next_client() {
  static std::atomic<std::uint32_t> last{0};
  return static_cast<std::uint64_t>(GetCurrentProcessId()) << 32 | ++last;
}

bool AutomationServer::is_used() const { return dispatch_count() > 0 || server_locks > 0; }

void AutomationServer::start() {
  if (com_function<HRESULT WINAPI(void*, DWORD)>("CoInitializeEx") == nullptr) {
    return;
  }
  stop_event_ = CreateEvent(nullptr, TRUE, FALSE, nullptr);
  thread_ = AfxBeginThread(run, this, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED);
  if (thread_ != nullptr) {
    thread_->m_bAutoDelete = FALSE;
    thread_->ResumeThread();
  }
}

/// The function of the thread of the server.
UINT AutomationServer::run(void* server) {
  if (!start_free_threads()) {
    return 0;
  }
  register_classes();
  std::vector<DWORD> classes;
  for (const std::string_view name : script_class_names()) {
    GUID id;
    DWORD number = 0;
    CComPtr<IClassFactory> factory;
    factory.Attach(new ClassFactory(name));
    if (SUCCEEDED(CLSIDFromString(to_wide(script_id(name, ScriptId::Class)).c_str(), &id)) &&
        SUCCEEDED(CoRegisterClassObject(id, factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &number))) {
      classes.push_back(number);
    }
  }
  WaitForSingleObject(static_cast<AutomationServer*>(server)->stop_event_, INFINITE);
  for (const DWORD number : classes) {
    CoRevokeClassObject(number);
  }
  CoUninitialize();
  return 0;
}

void AutomationServer::stop() {
  if (thread_ == nullptr) {
    return;
  }
  server_stops = true;
  SetEvent(stop_event_);
  // An object can wait for an answer of this thread, thus this thread must
  // look at the messages that others send.
  constexpr DWORD kLongest = 5000;
  const DWORD start = GetTickCount();
  HANDLE thread = thread_->m_hThread;
  while (MsgWaitForMultipleObjects(1, &thread, FALSE, 100, QS_SENDMESSAGE) != WAIT_OBJECT_0 &&
         GetTickCount() - start < kLongest) {
    MSG message;
    PeekMessage(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
  }
  delete std::exchange(thread_, nullptr);
  CloseHandle(std::exchange(stop_event_, nullptr));
}

}  // namespace openpcomm

#else

namespace openpcomm {

std::uint64_t next_client() {
  static std::atomic<std::uint64_t> last{0};
  return ++last;
}
void AutomationServer::start() {}
void AutomationServer::stop() {}
bool AutomationServer::is_used() const { return false; }

}  // namespace openpcomm

#endif
