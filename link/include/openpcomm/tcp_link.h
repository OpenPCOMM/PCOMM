// SPDX-License-Identifier: AGPL-3.0-only
// A TCP connection over IPv4 or IPv6.
#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/link.h"

namespace openpcomm {

namespace sockets {
struct Lookup;
}  // namespace sockets

/// Asks for one window message when a socket has data. The link calls the
/// function again after it reads the data.
/// @param socket   The number of the socket.
/// @param window   The window, or nullptr before the link closes the socket.
/// @param message  The number of the message.
using SocketWatcher = void (*)(int socket, void* window, unsigned message);

/// Set the function that watches the sockets. Only a program with windows on
/// a system other than Windows needs it. Call it before the first connection.
void set_socket_watcher(SocketWatcher watcher);

/// A TCP connection. The link tries each address of the host until one
/// answers. A thread looks for the addresses, because that function of the
/// operating system waits.
class TcpLink : public Link {
 public:
  /// @param host  The name or the address of the host.
  /// @param port  The TCP port.
  TcpLink(std::string host, int port);
  ~TcpLink() override;

  class Socket;
  /// Use a connection that the other computer started.
  /// @param socket  The socket of the connection.
  /// @param host    The name of the other computer.
  /// @param port    The TCP port.
  TcpLink(std::unique_ptr<Socket> socket, std::string host, int port);

  void open() override;
  void close() override;
  std::vector<std::uint8_t> poll() override;
  void send(std::span<const std::uint8_t> data) override;

  std::size_t unsent() const override { return queue_.size(); }
  void finish() override;
  bool ended() const override { return ended_; }
  std::unique_ptr<Link> other_port(int port) const override;
  void set_window(void* window, unsigned message) override {
    window_ = window;
    message_ = message;
  }

  /// Set the time to wait for one address before the link tries the next.
  void set_connect_timeout(std::chrono::milliseconds timeout) { timeout_ = timeout; }

 private:
  using Clock = std::chrono::steady_clock;

  void connect_next(const std::string& error);
  void check_connect();
  void send_queue();
  std::vector<std::uint8_t> receive();
  void fail(const std::string& error);

  std::string host_;
  int port_;
  std::chrono::milliseconds timeout_ = std::chrono::seconds(10);
  std::shared_ptr<sockets::Lookup> known_;   ///< The address, if the link must not look for it.
  std::shared_ptr<sockets::Lookup> lookup_;  ///< The thread also holds this object.
  std::unique_ptr<Socket> socket_;
  std::size_t next_address_ = 0;
  Clock::time_point connect_start_;
  std::vector<std::uint8_t> queue_;
  bool finishing_ = false;  ///< True if the connection closes for this side after the queue is empty.
  bool ended_ = false;
  void* window_ = nullptr;
  unsigned message_ = 0;
};

}  // namespace openpcomm
