// SPDX-License-Identifier: AGPL-3.0-only
// TCP connections in the two directions between this computer and one other.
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

/// Makes the connections to one computer, and accepts the ones from it.
class StreamPort : public LinkStatus {
 public:
  /// The network addresses of the two computers, in binary form.
  struct Route {
    Bytes own;
    Bytes other;
  };

  /// Look for the other computer, and start to accept connections.
  virtual void open() = 0;
  /// Stop to accept connections. The connections that exist continue.
  virtual void close() = 0;
  /// Do the work that is possible now.
  /// @return The new connections that the other computer started.
  virtual std::vector<std::unique_ptr<Link>> poll() = 0;
  /// Start a connection to the other computer.
  virtual std::unique_ptr<Link> connect() = 0;
  /// Return the addresses, when the state is Open.
  virtual Route route() const = 0;
};

/// Uses the same TCP port for the two directions.
class TcpPort : public StreamPort {
 public:
  /// @param host  The name or the address of the other computer.
  /// @param port  The port of the two computers.
  TcpPort(std::string host, int port);
  ~TcpPort() override;

  void open() override;
  void close() override;
  std::vector<std::unique_ptr<Link>> poll() override;
  std::unique_ptr<Link> connect() override;
  Route route() const override;
  void set_window(void* window, unsigned message) override {
    window_ = window;
    message_ = message;
  }

 private:
  class Listener;

  void start_listener();
  void fail(const std::string& error);

  std::string host_;
  int port_;
  std::shared_ptr<sockets::Lookup> lookup_;  ///< The thread also holds this object.
  std::unique_ptr<Listener> listener_;
  void* window_ = nullptr;
  unsigned message_ = 0;
};

}  // namespace openpcomm
