// SPDX-License-Identifier: AGPL-3.0-only
// An emulator without windows and a program in the same process, for the
// tests of the programming interfaces.
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "host_script.h"
#include "openpcomm/hllapi.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session_service.h"
#include "test.h"

namespace test {

/// A session with a host that sends the next screen after each request.
class TestSession : public openpcomm::ServiceSession {
 public:
  TestSession(char letter, openpcomm::SessionType type, std::unique_ptr<openpcomm::Session> session)
      : data_{.letter = letter, .name = "host", .type = type, .connected = true, .wanted = true}, session_(std::move(session)) {}

  /// Make a 3270 session that has a connection.
  static std::unique_ptr<TestSession> make_3270(char letter);

  openpcomm::ApiSession describe() const override { return data_; }
  openpcomm::Session& session() override { return *session_; }
  void flush() override {}
  void beep() override { ++beeps; }
  openpcomm::ApiResult connect(bool connected) override {
    data_.connected = data_.wanted = connected;
    return openpcomm::ApiResult::Ok;
  }
  openpcomm::ApiResult play(const std::string& name) override {
    macro = name;
    return name == "none" ? openpcomm::ApiResult::NotFound : openpcomm::ApiResult::Ok;
  }
  openpcomm::ApiResult play_text(const std::string& text) override {
    macro = text;
    data_.playing = true;
    return openpcomm::ApiResult::Ok;
  }
  /// End the macro that plays.
  void end_macro(bool failed) { data_.playing = false, data_.macro_failed = failed; }
  std::optional<openpcomm::Block> mark() const override { return marked; }
  openpcomm::ApiResult perform(openpcomm::ApiCommand command) override {
    commands.push_back(command);
    return openpcomm::ApiResult::Ok;
  }
  openpcomm::ApiResult transfer(bool send, const std::string& command, int timeout) override {
    transfer_command = (send ? "send " : "receive ") + command + " " + std::to_string(timeout);
    return openpcomm::ApiResult::Ok;
  }
  openpcomm::ApiProgress progress() override { return transfer_state; }
  void cancel_transfer() override { transfer_state.state = openpcomm::ApiProgress::State::Cancelled; }
  openpcomm::ApiWindow window() override { return window_state; }
  openpcomm::ApiResult set_window(const openpcomm::ApiWindow& window) override {
    window_state = window;
    return openpcomm::ApiResult::Ok;
  }
  openpcomm::ApiResult rename(openpcomm::ApiName name, const std::string& text) override {
    names[name] = text;
    return openpcomm::ApiResult::Ok;
  }

  /// Show a 3270 screen.
  /// @param screen  The record of the host in the notation of the scripts.
  void show(const std::string& screen);
  /// Send the output to the host. It answers with the next screen.
  /// @return True if the host sent data.
  bool run();

  /// Permit programs to use the session, or not.
  void permit(bool permitted) { data_.permitted = permitted; }

  std::deque<std::string> screens;  ///< The answers of the host.
  openpcomm::Bytes sent;            ///< The bytes that the host received.
  int beeps = 0;
  std::optional<openpcomm::Block> marked;
  std::string macro, transfer_command;
  std::vector<openpcomm::ApiCommand> commands;
  openpcomm::ApiProgress transfer_state;
  openpcomm::ApiWindow window_state;
  std::map<openpcomm::ApiName, std::string> names;

 private:
  openpcomm::ApiSession data_;
  std::unique_ptr<openpcomm::Session> session_;
};

/// The emulator, and Windows for the programs. The time moves only when a
/// program waits.
class TestEmulator : public openpcomm::ServiceHost, public openpcomm::HllapiSystem {
 public:
  /// Add a session.
  TestSession& add(std::unique_ptr<TestSession> session);
  /// Remove a session, as when its window closes.
  void remove(char letter);
  /// Return a session. It must be active.
  TestSession& at(char letter);

  // The emulator.
  std::vector<openpcomm::ServiceSession*> sessions() override;
  openpcomm::ApiResult start(const std::string& profile, char& letter, openpcomm::ApiShow show) override;
  openpcomm::ApiResult stop(openpcomm::ServiceSession& session, openpcomm::ApiSave save) override;
  void notify(const openpcomm::ApiNotice& notice, int code) override;

  // Windows.
  std::optional<openpcomm::Bytes> call(const openpcomm::Bytes& request) override;
  void sleep(std::chrono::milliseconds time) override;
  Clock::time_point now() override { return time; }
  const openpcomm::PcCodePage& code_page() const override { return *openpcomm::PcCodePage::find(1252); }
  std::uint32_t message() override { return 0xc123; }
  Event make_event() override;
  void signal_event(std::uint32_t handle) override { events[handle] = true; }
  void reset_event(std::uint32_t handle) override { events[handle] = false; }
  void close_event(std::uint32_t handle) override { events.erase(handle); }
  void post(std::uint64_t window, std::uint32_t message, std::uint64_t wparam, std::uint32_t lparam) override;
  std::uint32_t allocate(std::size_t size) override;
  void release(std::uint32_t address) override { buffers.erase(address); }
  std::uint8_t* memory(std::uint32_t address) override;

  openpcomm::SessionService service{*this};
  bool active = true;  ///< False if the emulator does not operate.
  Clock::time_point time{};
  std::vector<std::string> log;  ///< The sessions that started and stopped, and the messages.
  std::map<std::uint32_t, bool> events;
  std::map<std::uint32_t, openpcomm::Bytes> buffers;
  std::function<void()> on_sleep;  ///< What the user does while a program waits.

 private:
  std::vector<std::unique_ptr<TestSession>> sessions_;
  std::uint32_t next_handle_ = 0x100;
};

/// The screen of a logon in the notation of the scripts: USER with a field of
/// 12 positions, PASS with a field of 8 positions that does not show.
inline constexpr const char* kLogonScreen =
    "f5 c3 11 40 40 1d 60 \"USER\" 11 40 c6 1d 40 13 11 40 5d 1d 60 11 c1 50 1d 60 \"PASS\" 11 c1 d6 1d 4c "
    "11 c1 5f 1d 60";

}  // namespace test
