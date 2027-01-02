// SPDX-License-Identifier: AGPL-3.0-only
// Datagrams: messages that the network can lose, repeat or put in a
// different order.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/link.h"

namespace openpcomm {

namespace sockets {
struct Lookup;
}  // namespace sockets

/// Sends datagrams to one computer, and receives the ones from it.
class DatagramPort : public LinkStatus {
 public:
  /// A datagram that arrived.
  struct Datagram {
    int port = 0;  ///< The port of this computer that received it.
    Bytes data;
  };

  /// Look for the other computer, and start to receive.
  virtual void open() = 0;
  /// Stop to receive.
  virtual void close() = 0;
  /// Do the work that is possible now.
  /// @return The datagrams that arrived.
  virtual std::vector<Datagram> poll() = 0;
  /// Send a datagram. The network can lose it, and then there is no error.
  /// @param port  The port of the other computer. The datagram comes from
  ///              the port with the same number, if this object uses it.
  /// @param data  The data.
  virtual void send(int port, ByteView data) = 0;
};

/// Sends and receives datagrams with UDP over IPv4 or IPv6.
class UdpPort : public DatagramPort {
 public:
  /// @param host   The name or the address of the other computer.
  /// @param ports  The ports of this computer.
  UdpPort(std::string host, std::vector<int> ports);
  ~UdpPort() override;

  void open() override;
  void close() override;
  std::vector<Datagram> poll() override;
  void send(int port, ByteView data) override;
  void set_window(void* window, unsigned message) override {
    window_ = window;
    message_ = message;
  }

 private:
  class Socket;

  void start_sockets();
  void fail(const std::string& error);

  std::string host_;
  std::vector<int> ports_;
  std::shared_ptr<sockets::Lookup> lookup_;  ///< The thread also holds this object.
  std::vector<std::unique_ptr<Socket>> sockets_;
  int errors_ = 0;  ///< The number of errors since the last datagram.
  void* window_ = nullptr;
  unsigned message_ = 0;
};

}  // namespace openpcomm
