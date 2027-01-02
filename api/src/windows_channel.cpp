// SPDX-License-Identifier: AGPL-3.0-only
#ifdef _WIN32

#include "openpcomm/windows_channel.h"

#include <atomic>
#include <cstdio>
#include <cstring>

namespace openpcomm {

namespace {

/// The start of the shared memory. The data comes after it.
struct Header {
  std::uint32_t size;      ///< The size of the request or of the answer.
  std::uint32_t answered;  ///< 1 if the data is an answer.
};

/// Windows gives memory only to the parts that have data.
constexpr DWORD kSize = 1024 * 1024;
constexpr DWORD kSpace = kSize - sizeof(Header);

/// Return the name of the memory with a number.
std::string memory_name(DWORD process, DWORD number) {
  char out[64];
  std::snprintf(out, sizeof out, "OpenPCOMM.Api.%lu.%lu", process, number);
  return out;
}

/// Return a number that no other part of this process has.
DWORD next_number() {
  static std::atomic<DWORD> last{0};
  return ++last;
}

}  // namespace

UINT WindowsChannel::message() {
  static const UINT number = RegisterWindowMessageA("OpenPCOMM.Api.Call");
  return number;
}

bool WindowsChannel::open() {
  if (memory_ != nullptr) {
    return true;
  }
  number_ = next_number();
  mapping_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kSize,
                                memory_name(GetCurrentProcessId(), number_).c_str());
  memory_ = mapping_ == nullptr ? nullptr : static_cast<std::uint8_t*>(MapViewOfFile(mapping_, FILE_MAP_WRITE, 0, 0, 0));
  if (memory_ == nullptr) {
    close();
  }
  return memory_ != nullptr;
}

void WindowsChannel::close() {
  if (memory_ != nullptr) {
    UnmapViewOfFile(memory_);
    memory_ = nullptr;
  }
  if (mapping_ != nullptr) {
    CloseHandle(mapping_);
    mapping_ = nullptr;
  }
}

std::optional<Bytes> WindowsChannel::call(ByteView request) {
  const HWND window = FindWindowA(kWindowClass, nullptr);
  if (window == nullptr || request.size() > kSpace || !open()) {
    return std::nullopt;
  }
  Header header{static_cast<std::uint32_t>(request.size()), 0};
  std::memcpy(memory_, &header, sizeof header);
  std::memcpy(memory_ + sizeof header, request.data(), request.size());
  constexpr UINT kLongest = 30000;  // In milliseconds.
  DWORD_PTR result = 0;
  const LRESULT sent = SendMessageTimeoutA(window, message(), GetCurrentProcessId(), static_cast<LPARAM>(number_),
                                           SMTO_ABORTIFHUNG, kLongest, &result);
  std::memcpy(&header, memory_, sizeof header);
  if (sent == 0 || result == 0 || header.answered == 0 || header.size > kSpace) {
    // The emulator can write to the memory later, thus do not use it again.
    close();
    return std::nullopt;
  }
  return Bytes(memory_ + sizeof header, memory_ + sizeof header + header.size);
}

LRESULT WindowsChannel::answer(DWORD process, DWORD number, const std::function<Bytes(ByteView)>& answer) {
  const HANDLE mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, memory_name(process, number).c_str());
  if (mapping == nullptr) {
    return 0;
  }
  LRESULT result = 0;
  if (auto* const memory = static_cast<std::uint8_t*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0))) {
    Header header;
    std::memcpy(&header, memory, sizeof header);
    if (header.size <= kSpace) {
      // The other program can change the memory, thus make a copy first.
      const Bytes request(memory + sizeof header, memory + sizeof header + header.size);
      const Bytes reply = answer(request);
      if (reply.size() <= kSpace) {
        std::memcpy(memory + sizeof header, reply.data(), reply.size());
        header = {static_cast<std::uint32_t>(reply.size()), 1};
        std::memcpy(memory, &header, sizeof header);
        result = 1;
      }
    }
    UnmapViewOfFile(memory);
  }
  CloseHandle(mapping);
  return result;
}

std::optional<Bytes> ChannelPool::call(ByteView request) {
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

const PcCodePage& program_code_page() {
  constexpr int kWestern = 1252;
  static const PcCodePage* const page = [] {
    const PcCodePage* const own = PcCodePage::find(static_cast<int>(GetACP()));
    return own == nullptr || own->number() == PcCodePage::kUtf8 ? PcCodePage::find(kWestern) : own;
  }();
  return *page;
}

void wait_quietly(std::chrono::milliseconds time) {
  const DWORD start = GetTickCount();
  const DWORD length = static_cast<DWORD>(time.count());
  for (DWORD passed = 0; passed < length; passed = GetTickCount() - start) {
    if (MsgWaitForMultipleObjects(0, nullptr, FALSE, length - passed, QS_SENDMESSAGE) == WAIT_TIMEOUT) {
      return;
    }
    // This function does the messages that other threads sent.
    MSG message;
    PeekMessageA(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
  }
}

HANDLE make_shared_event(std::string& name) {
  char text[64];
  std::snprintf(text, sizeof text, "OpenPCOMM.Event.%lu.%lu", GetCurrentProcessId(), next_number());
  name = text;
  return CreateEventA(nullptr, TRUE, FALSE, text);
}

bool start_emulator(HMODULE module) {
  if (is_emulator_active()) {
    return true;
  }
  /// Start the program in a folder.
  const auto start = [](std::string folder) {
    if (const std::size_t end = folder.find_last_of('\\'); end != std::string::npos) {
      folder.resize(end);
    }
    const std::string program = folder + "\\openpcomm.exe";
    std::string line = "\"" + program + "\" /api";
    STARTUPINFOA info{};
    info.cb = sizeof info;
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info, &process)) {
      return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
  };
  char path[MAX_PATH] = "";
  GetModuleFileNameA(module, path, MAX_PATH);
  // The program writes its path for the user, and the setup program can write
  // it for all users.
  const auto start_from = [&](HKEY root) {
    LONG size = sizeof path;
    return RegQueryValueA(root, "Software\\OpenPCOMM\\Program", path, &size) == ERROR_SUCCESS && start(path);
  };
  if (!start(path) && !start_from(HKEY_CURRENT_USER) && !start_from(HKEY_LOCAL_MACHINE)) {
    return false;
  }
  constexpr int kTries = 300;
  constexpr DWORD kPause = 50;
  for (int i = 0; i < kTries && !is_emulator_active(); ++i) {
    wait_quietly(std::chrono::milliseconds(kPause));
  }
  return is_emulator_active();
}

}  // namespace openpcomm

#endif
