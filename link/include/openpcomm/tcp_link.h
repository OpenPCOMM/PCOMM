// SPDX-License-Identifier: AGPL-3.0-only
// A TCP connection over IPv4 or IPv6.
#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/link.h"

namespace openpcomm {

/// A TCP connection. The link tries each address of the host until one
/// answers. A thread looks for the addresses, because that function of the
/// operating system waits.
class TcpLink : public Link {
 public:
  /// @param host  The name or the address of the host.
  /// @param port  The TCP port.
  TcpLink(std::string host, int port);
  ~TcpLink() override;

  void open() override;
  void close() override;
  std::vector<std::uint8_t> poll() override;
  void send(std::span<const std::uint8_t> data) override;

  void set_window(void* window, unsigned message) override {
    window_ = window;
    message_ = message;
  }

  /// Set the time to wait for one address before the link tries the next.
  void set_connect_timeout(std::chrono::milliseconds timeout) { timeout_ = timeout; }

 private:
  struct Lookup;
  class Socket;
  using Clock = std::chrono::steady_clock;

  void connect_next(const std::string& error);
  void check_connect();
  void send_queue();
  std::vector<std::uint8_t> receive();
  void fail(const std::string& error);

  std::string host_;
  int port_;
  std::chrono::milliseconds timeout_ = std::chrono::seconds(10);
  std::shared_ptr<Lookup> lookup_;  ///< The thread also holds this object.
  std::unique_ptr<Socket> socket_;
  std::size_t next_address_ = 0;
  Clock::time_point connect_start_;
  std::vector<std::uint8_t> queue_;
  void* window_ = nullptr;
  unsigned message_ = 0;
};

}  // namespace openpcomm
