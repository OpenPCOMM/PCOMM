// SPDX-License-Identifier: AGPL-3.0-only
// PCSECLVC.DLL: the functions for the C++ classes in eclall.hpp.
#include <windows.h>

#include <atomic>

#include "openpcomm/ecl_system.h"
#include "openpcomm/windows_channel.h"
#include "windows_hllapi.h"

namespace openpcomm {

namespace {

HINSTANCE this_module = nullptr;

/// A thread that calls a function.
class ThreadTask final : public EclTask {
 public:
  explicit ThreadTask(std::function<bool()> step) {
    auto* const state = new State(std::move(step));
    state_ = state->share();
    thread_ = CreateThread(nullptr, 0, run, state, 0, &number_);
    if (thread_ == nullptr) {
      state->release();
      throw std::bad_alloc();
    }
  }
  ~ThreadTask() override {
    SetEvent(state_->stop);
    // The thread can send messages to a window of this thread.
    constexpr std::chrono::milliseconds kPause{5};
    while (GetCurrentThreadId() != number_ && WaitForSingleObject(thread_, 0) == WAIT_TIMEOUT) {
      wait_quietly(kPause);
    }
    CloseHandle(thread_);
    state_->release();
  }

 private:
  /// The object and the thread share this.
  struct State {
    explicit State(std::function<bool()> function) : step(std::move(function)) {}
    State* share() { return ++users, this; }
    void release() {
      if (--users == 0) {
        CloseHandle(stop);
        delete this;
      }
    }
    std::function<bool()> step;
    HANDLE stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    std::atomic<int> users{1};
  };

  static DWORD WINAPI run(void* data) {
    constexpr DWORD kPause = 50;
    auto* const state = static_cast<State*>(data);
    while (WaitForSingleObject(state->stop, 0) == WAIT_TIMEOUT && state->step() &&
           WaitForSingleObject(state->stop, kPause) == WAIT_TIMEOUT) {
    }
    state->release();
    return 0;
  }

  State* state_ = nullptr;
  HANDLE thread_ = nullptr;
  DWORD number_ = 0;
};

class WindowsEclSystem final : public EclSystem {
 public:
  ApiTransport& transport() override { return transport_; }
  std::uint64_t new_client() override {
    // The numbers of threads, which EHLLAPI uses, are smaller.
    constexpr std::uint32_t kFirst = 0x80000000;
    return client_number(kFirst | ++clients_);
  }
  const PcCodePage& code_page() override { return program_code_page(); }
  void start_emulator() override { openpcomm::start_emulator(this_module); }
  std::unique_ptr<EclTask> repeat(std::function<bool()> step) override {
    return std::make_unique<ThreadTask>(std::move(step));
  }

 private:
  OnWindows<ApiTransport, ChannelPool> transport_;
  std::atomic<std::uint32_t> clients_{0};
};

}  // namespace

EclSystem& EclSystem::get() {
  // The object stays until the process ends.
  static auto& system = *new WindowsEclSystem;
  return system;
}

}  // namespace openpcomm

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) {
    openpcomm::this_module = module;
  }
  return TRUE;
}
