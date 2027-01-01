// SPDX-License-Identifier: AGPL-3.0-only
#include "api_host.h"

#include <algorithm>

namespace test {

using namespace openpcomm;

std::unique_ptr<TestSession> TestSession::make_3270(char letter) {
  auto session = std::make_unique<Session3270>(Session3270::Options{});
  session->connected({});
  session->receive(bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL "
                         "END-OF-RECORD IAC DO BINARY IAC WILL BINARY"),
                   {});
  session->take_output();
  auto out = std::make_unique<TestSession>(letter, SessionType::Display3270, std::move(session));
  out->show(kLogonScreen);
  return out;
}

void TestSession::show(const std::string& screen) { session_->receive(bytes(screen + " IAC EOR"), {}); }

bool TestSession::run() {
  const Bytes data = session_->take_output();
  if (data.empty()) {
    return false;
  }
  append(sent, data);
  if (screens.empty()) {
    return false;
  }
  show(screens.front());
  screens.pop_front();
  return true;
}

TestSession& TestEmulator::add(std::unique_ptr<TestSession> session) {
  sessions_.push_back(std::move(session));
  return *sessions_.back();
}

void TestEmulator::remove(char letter) {
  std::erase_if(sessions_, [letter](const auto& item) { return item->describe().letter == letter; });
  service.closed(letter);
}

TestSession& TestEmulator::at(char letter) {
  return **std::ranges::find_if(sessions_, [letter](const auto& item) { return item->describe().letter == letter; });
}

std::vector<ServiceSession*> TestEmulator::sessions() {
  std::vector<ServiceSession*> out;
  for (const auto& session : sessions_) {
    out.push_back(session.get());
  }
  return out;
}

ApiResult TestEmulator::start(const std::string& profile, char& letter, ApiShow show) {
  if (profile.find(".ws") == std::string::npos) {
    return ApiResult::NotFound;
  }
  letter = letter == 0 ? 'Z' : letter;
  log.push_back("start " + profile + " " + letter + " " + std::to_string(static_cast<int>(show)));
  add(TestSession::make_3270(letter));
  return ApiResult::Ok;
}

ApiResult TestEmulator::stop(ServiceSession& session, ApiSave save) {
  const char letter = session.describe().letter;
  log.push_back(std::string("stop ") + letter + " " + std::to_string(static_cast<int>(save)));
  remove(letter);
  return ApiResult::Ok;
}

void TestEmulator::notify(const ApiNotice& notice, int code) {
  if (notice.kind == ApiNotice::Kind::Message) {
    post(notice.window, notice.message, notice.parameter, static_cast<std::uint32_t>(code) << 16 | notice.function);
  } else if (notice.kind == ApiNotice::Kind::Event) {
    signal_event(static_cast<std::uint32_t>(std::stoul(notice.event)));
  }
}

void TestEmulator::post(std::uint64_t window, std::uint32_t message, std::uint64_t wparam, std::uint32_t lparam) {
  log.push_back("message " + std::to_string(window) + " " + std::to_string(message) + " " + std::to_string(wparam) + " " +
                std::to_string(lparam >> 16) + " " + std::to_string(lparam & 0xffff));
}

std::optional<Bytes> TestEmulator::call(const Bytes& request) {
  if (!active) {
    return std::nullopt;
  }
  const auto values = from_bytes<ApiRequest>(request);
  CHECK(values.has_value());
  return to_bytes(service.answer(*values));
}

void TestEmulator::sleep(std::chrono::milliseconds duration) {
  time += duration;
  if (on_sleep) {
    on_sleep();
  }
  for (const auto& session : sessions_) {
    service.changed(*session, session->run());
  }
}

HllapiSystem::Event TestEmulator::make_event() {
  const std::uint32_t handle = next_handle_++;
  events[handle] = false;
  return {handle, std::to_string(handle)};
}

std::uint32_t TestEmulator::allocate(std::size_t size) {
  const std::uint32_t address = next_handle_++ << 12;
  buffers[address].resize(size);
  return address;
}

std::uint8_t* TestEmulator::memory(std::uint32_t address) {
  const auto found = buffers.find(address);
  return found == buffers.end() ? nullptr : found->second.data();
}

}  // namespace test
