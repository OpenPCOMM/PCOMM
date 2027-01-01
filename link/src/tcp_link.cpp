// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/tcp_link.h"

#include <atomic>
#include <utility>

#include "socket_api.h"

#ifndef _WIN32
#include <sys/select.h>
#endif

namespace openpcomm {

namespace {

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;  // Give an error, not a signal.
#else
constexpr int kSendFlags = 0;
#endif

// One poll() does not read more than this, thus the window stays active.
constexpr std::size_t kMaxReceive = 256 * 1024;

}  // namespace

/// The result of the thread that looks for the addresses.
struct TcpLink::Lookup {
  std::atomic<bool> done = false;
  std::vector<sockets::Address> addresses;  ///< Read it only after done.
};

/// Owns one socket and closes it.
class TcpLink::Socket {
 public:
  /// @param family  AF_INET or AF_INET6.
  explicit Socket(int family) : handle_(sockets::make_socket(family)) {}
  ~Socket() {
    if (handle_ != sockets::kNoSocket) {
      sockets::close_socket(handle_);
    }
  }
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;
  sockets::Handle get() const { return handle_; }

 private:
  sockets::Handle handle_;
};

TcpLink::TcpLink(std::string host, int port) : host_(std::move(host)), port_(port) {}
TcpLink::~TcpLink() = default;

void TcpLink::open() {
  close();
  if (!sockets::start()) {
    fail("This computer has no TCP/IP network.");
    return;
  }
  set_state(LinkState::Connecting);
  if (known_ != nullptr) {
    lookup_ = known_;
    connect_next("");
    return;
  }
  lookup_ = std::make_shared<Lookup>();
  sockets::run_in_thread([lookup = lookup_, host = host_, port = port_] {
    lookup->addresses = sockets::find_addresses(host, port);
    lookup->done = true;
  });
}

std::unique_ptr<Link> TcpLink::other_port(int port) const {
  if (state() != LinkState::Open) {
    return nullptr;
  }
  auto out = std::make_unique<TcpLink>(host_, port);
  out->known_ = std::make_shared<Lookup>();
  out->known_->addresses.push_back(sockets::with_port(lookup_->addresses[next_address_ - 1], port));
  out->known_->done = true;
  return out;
}

void TcpLink::close() {
  socket_.reset();
  lookup_.reset();
  queue_.clear();
  finishing_ = false;
  ended_ = false;
  next_address_ = 0;
  set_state(LinkState::Closed);
}

/// End the connection because of an error.
void TcpLink::fail(const std::string& error) {
  close();
  set_state(LinkState::Failed, error);
}

/// Start a connection to the next address of the host.
/// @param error  The error of the last address. The user sees it if there
///               are no more addresses.
void TcpLink::connect_next(const std::string& error) {
  std::string last = error;
  while (next_address_ < lookup_->addresses.size()) {
    const sockets::Address& address = lookup_->addresses[next_address_++];
    socket_ = std::make_unique<Socket>(address.data.ss_family);
    sockets::send_messages(socket_->get(), window_, message_);
    if (socket_->get() != sockets::kNoSocket &&
        (::connect(socket_->get(), reinterpret_cast<const sockaddr*>(&address.data), address.size) == 0 ||
         sockets::is_waiting(sockets::last_error()))) {
      connect_start_ = Clock::now();
      return;
    }
    last = sockets::error_text(sockets::last_error());
  }
  fail(last);
}

/// Look if the connection is complete.
void TcpLink::check_connect() {
  const sockets::Handle handle = socket_->get();
  fd_set writable, failed;
  FD_ZERO(&writable);
  FD_ZERO(&failed);
  FD_SET(handle, &writable);
  FD_SET(handle, &failed);  // Windows tells about a refused connection here.
  timeval no_time{};
  if (::select(static_cast<int>(handle) + 1, nullptr, &writable, &failed, &no_time) <= 0) {
    if (Clock::now() - connect_start_ > timeout_) {
      connect_next("The host did not answer.");
    }
    return;
  }
  int error = 0;
  socklen_t size = sizeof error;
  ::getsockopt(handle, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
  if (error != 0 || !FD_ISSET(handle, &writable)) {
    connect_next(error != 0 ? sockets::error_text(error) : "The host refused the connection.");
    return;
  }
  set_state(LinkState::Open);
}

std::vector<std::uint8_t> TcpLink::poll() {
  if (state() == LinkState::Connecting) {
    if (!lookup_->done) {
      return {};
    }
    if (!socket_) {
      connect_next("The host name " + host_ + " has no address.");
    } else {
      check_connect();
    }
  }
  if (state() != LinkState::Open) {
    return {};
  }
  send_queue();
  if (state() != LinkState::Open) {
    return {};
  }
  std::vector<std::uint8_t> data = receive();
  if (state() == LinkState::Open) {
    sockets::continue_messages(socket_->get(), window_, message_);
  }
  return data;
}

void TcpLink::send(std::span<const std::uint8_t> data) {
  if (state() == LinkState::Closed || state() == LinkState::Failed) {
    return;
  }
  queue_.insert(queue_.end(), data.begin(), data.end());
  if (state() == LinkState::Open) {
    send_queue();
  }
}

/// Send as much of the queue as the network accepts.
void TcpLink::send_queue() {
  std::size_t sent = 0;
  while (sent < queue_.size()) {
    const auto count = ::send(socket_->get(), reinterpret_cast<const char*>(queue_.data()) + sent,
                              static_cast<int>(queue_.size() - sent), kSendFlags);
    if (count < 0) {
      if (const int error = sockets::last_error(); !sockets::is_waiting(error)) {
        fail(sockets::error_text(error));
        return;
      }
      break;
    }
    sent += static_cast<std::size_t>(count);
  }
  queue_.erase(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(sent));
  if (finishing_ && queue_.empty()) {
    finishing_ = false;
    constexpr int kSendDirection = 1;  // SD_SEND or SHUT_WR.
    ::shutdown(socket_->get(), kSendDirection);
  }
}

void TcpLink::finish() {
  finishing_ = true;
  if (state() == LinkState::Open) {
    send_queue();
  }
}

/// Read the data that arrived.
std::vector<std::uint8_t> TcpLink::receive() {
  std::vector<std::uint8_t> out;
  char buffer[16 * 1024];
  while (out.size() < kMaxReceive) {
    const auto count = ::recv(socket_->get(), buffer, sizeof buffer, 0);
    if (count > 0) {
      out.insert(out.end(), buffer, buffer + count);
      continue;
    }
    if (count == 0) {
      fail("The host closed the connection.");
      ended_ = true;
    } else if (const int error = sockets::last_error(); !sockets::is_waiting(error)) {
      fail(sockets::error_text(error));
    }
    break;
  }
  return out;
}

}  // namespace openpcomm
