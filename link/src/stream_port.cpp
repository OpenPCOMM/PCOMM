// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/stream_port.h"

#include <utility>

#include "openpcomm/tcp_link.h"
#include "tcp_socket.h"

namespace openpcomm {

/// The socket that accepts the connections.
class TcpPort::Listener : public sockets::Owner {
 public:
  /// @param family  AF_INET or AF_INET6.
  /// @param port    The port of this computer.
  Listener(int family, int port) : Owner(sockets::make_listener(family, port)) {}
};

TcpPort::TcpPort(std::string host, int port) : host_(std::move(host)), port_(port) {}
TcpPort::~TcpPort() = default;

void TcpPort::open() {
  close();
  if (!sockets::start()) {
    fail("This computer has no TCP/IP network.");
    return;
  }
  set_state(LinkState::Connecting);
  lookup_ = sockets::start_lookup(host_, port_);
}

void TcpPort::close() {
  listener_.reset();
  lookup_.reset();
  set_state(LinkState::Closed);
}

/// Stop because of an error.
void TcpPort::fail(const std::string& error) {
  close();
  set_state(LinkState::Failed, error);
}

/// Make the socket after the address of the other computer is known.
void TcpPort::start_listener() {
  if (lookup_->addresses.empty()) {
    fail("The host name " + host_ + " has no address.");
    return;
  }
  listener_ = std::make_unique<Listener>(lookup_->addresses[0].data.ss_family, port_);
  if (listener_->get() == sockets::kNoSocket) {
    fail(sockets::error_text(sockets::last_error()));
    return;
  }
  sockets::send_messages(listener_->get(), window_, message_);
  set_state(LinkState::Open);
}

std::vector<std::unique_ptr<Link>> TcpPort::poll() {
  if (state() == LinkState::Connecting && lookup_->done) {
    start_listener();
  }
  std::vector<std::unique_ptr<Link>> out;
  if (state() != LinkState::Open) {
    return out;
  }
  sockets::Address source;
  for (;;) {
    const sockets::Handle handle = sockets::accept_socket(listener_->get(), source);
    if (handle == sockets::kNoSocket) {
      break;
    }
    // The object closes the socket if it is from a different computer.
    auto socket = std::make_unique<TcpLink::Socket>(sockets::Accepted{handle});
    if (sockets::is_same_computer(source, lookup_->addresses[0])) {
      out.push_back(std::make_unique<TcpLink>(std::move(socket), host_, port_));
      out.back()->set_window(window_, message_);
    }
  }
  sockets::continue_messages(listener_->get(), window_, message_);
  return out;
}

std::unique_ptr<Link> TcpPort::connect() {
  auto out = std::make_unique<TcpLink>(host_, port_);
  out->set_window(window_, message_);
  out->open();
  return out;
}

StreamPort::Route TcpPort::route() const {
  if (state() != LinkState::Open) {
    return {};
  }
  const sockets::Address& other = lookup_->addresses[0];
  return {sockets::address_bytes(sockets::own_address(other)), sockets::address_bytes(other)};
}

}  // namespace openpcomm
