// SPDX-License-Identifier: AGPL-3.0-only
// The part of the programming interfaces that operates in the other program.
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/api_types.h"

namespace openpcomm {

/// Moves the requests to the emulator, and gives the time.
class ApiTransport {
 public:
  using Clock = std::chrono::steady_clock;

  virtual ~ApiTransport() = default;
  /// Send a request and wait for the answer.
  /// @return No value if the emulator does not operate.
  virtual std::optional<Bytes> call(const Bytes& request) = 0;
  /// Wait before the next question about an event.
  virtual void sleep(std::chrono::milliseconds time) = 0;
  virtual Clock::time_point now() = 0;
  /// Return true if the program does not want to wait longer.
  virtual bool stopped() { return false; }
};

/// The requests of one program as functions.
class ApiClient {
 public:
  /// The time between two questions about the same event.
  static constexpr std::chrono::milliseconds kPause{20};

  /// @param transport  The transport. It must live longer than the client.
  /// @param client     The number of the program. Refer to ApiRequest.
  ApiClient(ApiTransport& transport, std::uint64_t client) : transport_(transport), client_(client) {}

  /// Send a request. If a different program has the lock, the function waits.
  ApiReply send(ApiRequest request);
  /// Send a request with numbers and a text.
  ApiReply send(ApiOperation operation, char session = 0, int first = 0, int second = 0, int third = 0,
                const std::string& text = {});

  /// Return all sessions.
  std::vector<ApiSession> sessions();
  /// Return the data of a session.
  /// @param result  Gets the result, if it is not a null pointer.
  std::optional<ApiSession> describe(char session, ApiResult* result = nullptr);
  /// Return the screen of a session.
  std::optional<ApiView> look(char session, ApiResult* result = nullptr);
  /// Return the window of a session.
  std::optional<ApiWindow> window(char session, ApiResult* result = nullptr);
  /// Change the window of a session.
  ApiResult set_window(char session, const ApiWindow& window);
  /// Return the state of the last file transfer.
  ApiProgress progress(char session);
  /// Do keys.
  /// @param codes  The codes. Refer to kApiKey.
  /// @return The result, and the number of keys that the session has now.
  ApiReply press(char session, const std::vector<std::uint32_t>& codes);
  /// Do keys. If the host works, wait for it and continue.
  /// @param limit  The longest time.
  ApiReply press_all(char session, std::vector<std::uint32_t> codes, std::chrono::milliseconds limit);
  /// Start a watch.
  /// @param options  The changes, or the largest number of keys.
  /// @param all      For keys: false for only the keys that the host gets.
  ApiResult watch(char session, ApiWatch watch, int options, bool all, const ApiNotice& notice);
  /// Stop each use of the sessions by this program.
  void leave() { send(ApiOperation::Leave); }

  /// Ask again and again until a function returns true.
  /// @param limit  The longest time, or no value for no limit.
  /// @param done   The function.
  /// @return False if the time ended, or if the program stopped the wait.
  template <typename Done>
  bool wait(std::optional<std::chrono::milliseconds> limit, Done done) {
    const auto start = transport_.now();
    while (!done()) {
      if (transport_.stopped() || (limit && transport_.now() - start >= *limit)) {
        return false;
      }
      transport_.sleep(kPause);
    }
    return true;
  }

  ApiTransport& transport() { return transport_; }
  std::uint64_t number() const { return client_; }

 private:
  template <typename T>
  std::optional<T> get(ApiOperation operation, char session, ApiResult* result);

  ApiTransport& transport_;
  std::uint64_t client_;
};

}  // namespace openpcomm
