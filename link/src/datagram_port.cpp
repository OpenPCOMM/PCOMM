// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/datagram_port.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "socket_api.h"

#ifndef _WIN32
#include <netinet/in.h>
#endif

namespace openpcomm {

namespace {

/// Return true if two addresses are the same computer. The ports can be
/// different.
bool is_same_computer(const sockaddr_storage& left, const sockaddr_storage& right) {
  if (left.ss_family != right.ss_family) {
    return false;
  }
  if (left.ss_family == AF_INET) {
    return std::memcmp(&reinterpret_cast<const sockaddr_in&>(left).sin_addr,
                       &reinterpret_cast<const sockaddr_in&>(right).sin_addr, sizeof(in_addr)) == 0;
  }
  return std::memcmp(&reinterpret_cast<const sockaddr_in6&>(left).sin6_addr,
                     &reinterpret_cast<const sockaddr_in6&>(right).sin6_addr, sizeof(in6_addr)) == 0;
}

}  // namespace

/// A socket and its port.
class UdpPort::Socket : public sockets::Owner {
 public:
  /// @param family  AF_INET or AF_INET6.
  /// @param port    The port of this computer.
  Socket(int family, int port) : Owner(sockets::make_datagram_socket(family, port)), port_(port) {}
  int port() const { return port_; }

 private:
  int port_;
};

UdpPort::UdpPort(std::string host, std::vector<int> ports) : host_(std::move(host)), ports_(std::move(ports)) {}
UdpPort::~UdpPort() = default;

void UdpPort::open() {
  close();
  if (!sockets::start()) {
    fail("This computer has no TCP/IP network.");
    return;
  }
  set_state(LinkState::Connecting);
  lookup_ = sockets::start_lookup(host_, 0);
}

void UdpPort::close() {
  sockets_.clear();
  lookup_.reset();
  set_state(LinkState::Closed);
}

/// Stop because of an error.
void UdpPort::fail(const std::string& error) {
  close();
  set_state(LinkState::Failed, error);
}

/// Make the sockets after the address of the other computer is known.
void UdpPort::start_sockets() {
  if (lookup_->addresses.empty()) {
    fail("The host name " + host_ + " has no address.");
    return;
  }
  for (const int port : ports_) {
    sockets_.push_back(std::make_unique<Socket>(lookup_->addresses[0].data.ss_family, port));
    if (sockets_.back()->get() == sockets::kNoSocket) {
      fail(sockets::error_text(sockets::last_error()));
      return;
    }
    sockets::send_messages(sockets_.back()->get(), window_, message_);
  }
  set_state(LinkState::Open);
}

std::vector<DatagramPort::Datagram> UdpPort::poll() {
  if (state() == LinkState::Connecting && lookup_->done) {
    start_sockets();
  }
  std::vector<Datagram> out;
  if (state() != LinkState::Open) {
    return out;
  }
  // One call does not read more than this, thus the window stays active.
  constexpr std::size_t kMaximumCount = 256;
  char buffer[16 * 1024];
  for (const auto& socket : sockets_) {
    while (out.size() < kMaximumCount) {
      sockaddr_storage source{};
      socklen_t size = sizeof source;
      const auto count = ::recvfrom(socket->get(), buffer, sizeof buffer, 0, reinterpret_cast<sockaddr*>(&source), &size);
      if (count < 0) {
        // Windows tells here that no program received an older datagram.
        // The protocol that uses the port finds that error itself.
        if (sockets::is_waiting(sockets::last_error())) {
          break;
        }
        constexpr int kTries = 8;
        if (++errors_ > kTries) {
          fail(sockets::error_text(sockets::last_error()));
          return out;
        }
        continue;
      }
      errors_ = 0;
      if (is_same_computer(source, lookup_->addresses[0].data)) {
        out.push_back({socket->port(), Bytes(buffer, buffer + count)});
      }
    }
    sockets::continue_messages(socket->get(), window_, message_);
  }
  return out;
}

void UdpPort::send(int port, ByteView data) {
  if (state() != LinkState::Open || sockets_.empty()) {
    return;
  }
  const auto own = std::ranges::find(sockets_, port, [](const auto& socket) { return socket->port(); });
  const sockets::Address address = sockets::with_port(lookup_->addresses[0], port);
  ::sendto((own != sockets_.end() ? *own : sockets_.front())->get(), reinterpret_cast<const char*>(data.data()),
           static_cast<int>(data.size()), 0, reinterpret_cast<const sockaddr*>(&address.data), address.size);
}

}  // namespace openpcomm
