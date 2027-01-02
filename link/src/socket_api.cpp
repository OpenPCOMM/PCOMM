// SPDX-License-Identifier: AGPL-3.0-only
#include "socket_api.h"

#include "openpcomm/tcp_link.h"

#include <cstring>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>

#include <cerrno>
#include <thread>
#endif

#ifdef __MSDOS__
#include <dosnet.h>

#include <mutex>
#endif

namespace openpcomm::sockets {

namespace {

/// Change a list of the operating system to addresses, and free the list.
/// @param list  The result of getaddrinfo.
/// @param free  The function freeaddrinfo.
template <typename Free>
std::vector<Address> copy_addresses(addrinfo* list, Free free) {
  std::vector<Address> out;
  for (const addrinfo* item = list; item != nullptr; item = item->ai_next) {
    Address address;
    if (static_cast<std::size_t>(item->ai_addrlen) <= sizeof address.data) {
      std::memcpy(&address.data, item->ai_addr, item->ai_addrlen);
      address.size = static_cast<int>(item->ai_addrlen);
      out.push_back(address);
    }
  }
  free(list);
  return out;
}

/// Return the request for getaddrinfo: TCP with IPv4 or IPv6.
addrinfo tcp_request() {
  addrinfo request{};
  request.ai_family = AF_UNSPEC;
  request.ai_socktype = SOCK_STREAM;
  request.ai_protocol = IPPROTO_TCP;
  return request;
}

/// Set the options that each connection uses.
void set_options(Handle socket) {
  const int on = 1;
  const auto set = [&](int level, int name) {
    setsockopt(socket, level, name, reinterpret_cast<const char*>(&on), sizeof on);
  };
  set(SOL_SOCKET, SO_KEEPALIVE);
  // A key must go to the host immediately.
  set(IPPROTO_TCP, TCP_NODELAY);
}

/// Set a socket to return an error when it must wait.
void do_not_wait(Handle socket) {
#ifdef _WIN32
  u_long on = 1;
  ioctlsocket(socket, FIONBIO, &on);
#else
  fcntl(socket, F_SETFL, fcntl(socket, F_GETFL) | O_NONBLOCK);
#endif
}

/// Set the code that last_error() returns.
void set_error(int error) {
#ifdef _WIN32
  WSASetLastError(error);
#else
  errno = error;
#endif
}

/// Close a socket, but keep the code of its error.
/// @return kNoSocket.
Handle close_with_error(Handle socket) {
  const int error = last_error();
  close_socket(socket);
  set_error(error);
  return kNoSocket;
}

/// Give a port of this computer to a new socket.
/// @param made    The socket, or kNoSocket.
/// @param family  AF_INET or AF_INET6.
/// @param port    The port.
/// @return The socket, or kNoSocket if there is an error.
Handle with_own_port(Handle made, int family, int port) {
  if (made == kNoSocket) {
    return made;
  }
  // The address with only zeros is the one for each adapter.
  Address own;
  own.data.ss_family = static_cast<decltype(own.data.ss_family)>(family);
  own.size = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
  own = with_port(own, port);
  if (::bind(made, reinterpret_cast<const sockaddr*>(&own.data), own.size) != 0) {
    return close_with_error(made);
  }
  do_not_wait(made);
  return made;
}

#ifdef _WIN32
/// The first function of each thread.
/// @param argument  The std::function to run. This function deletes it.
DWORD WINAPI thread_main(void* argument) {
  const auto* function = static_cast<std::function<void()>*>(argument);
  (*function)();
  delete function;
  return 0;
}
#endif

}  // namespace

Address with_port(Address address, int port) {
  // The port has the same place in the addresses of IPv4 and IPv6.
  reinterpret_cast<sockaddr_in&>(address.data).sin_port = htons(static_cast<unsigned short>(port));
  return address;
}

std::shared_ptr<Lookup> start_lookup(const std::string& host, int port) {
  auto out = std::make_shared<Lookup>();
  run_in_thread([out, host, port] {
    out->addresses = find_addresses(host, port);
    out->done = true;
  });
  return out;
}

Handle make_datagram_socket(int family, int port) {
  return with_own_port(::socket(family, SOCK_DGRAM, IPPROTO_UDP), family, port);
}

Handle make_listener(int family, int port) {
  const Handle socket = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
#ifndef _WIN32
  // The port can have old connections. This option has a different meaning
  // in Windows, and Windows does not need it.
  const int on = 1;
  setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
  const Handle made = with_own_port(socket, family, port);
  constexpr int kWaiting = 5;  // Windows 95 permits no more.
  if (made != kNoSocket && ::listen(made, kWaiting) != 0) {
    return close_with_error(made);
  }
  return made;
}

Handle accept_socket(Handle listener, Address& source) {
  socklen_t size = sizeof source.data;
  const Handle out = ::accept(listener, reinterpret_cast<sockaddr*>(&source.data), &size);
  if (out != kNoSocket) {
    source.size = static_cast<int>(size);
    do_not_wait(out);
    set_options(out);
  }
  return out;
}

bool is_same_computer(const Address& left, const Address& right) {
  return left.data.ss_family == right.data.ss_family && address_bytes(left) == address_bytes(right);
}

Bytes address_bytes(const Address& address) {
  const auto copy = [](const auto& field) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&field);
    return Bytes(bytes, bytes + sizeof field);
  };
  return address.data.ss_family == AF_INET ? copy(reinterpret_cast<const sockaddr_in&>(address.data).sin_addr)
                                           : copy(reinterpret_cast<const sockaddr_in6&>(address.data).sin6_addr);
}

Address own_address(const Address& other) {
  // A connection of a UDP socket sends nothing, but it selects the adapter.
  const Owner socket(::socket(other.data.ss_family, SOCK_DGRAM, IPPROTO_UDP));
  Address out;
  out.data.ss_family = other.data.ss_family;
  socklen_t size = sizeof out.data;
  if (socket.get() != kNoSocket &&
      ::connect(socket.get(), reinterpret_cast<const sockaddr*>(&other.data), other.size) == 0) {
    ::getsockname(socket.get(), reinterpret_cast<sockaddr*>(&out.data), &size);
  }
  out.size = static_cast<int>(size);
  return out;
}

#ifdef _WIN32

bool start() {
  static const bool started = [] {
    WSADATA data;
    // Winsock 2 is not on a new Windows 95. Use version 1.1 there.
    return WSAStartup(MAKEWORD(2, 2), &data) == 0 || WSAStartup(MAKEWORD(1, 1), &data) == 0;
  }();
  return started;
}

std::vector<Address> find_addresses(const std::string& host, int port) {
  const HMODULE library = GetModuleHandleA("ws2_32.dll");
  const auto load = [&]<typename Function>(Function*, const char* name) {
    return library == nullptr ? nullptr
                              : reinterpret_cast<Function*>(reinterpret_cast<void*>(GetProcAddress(library, name)));
  };
  const auto find = load(static_cast<decltype(::getaddrinfo)*>(nullptr), "getaddrinfo");
  const auto free = load(static_cast<decltype(::freeaddrinfo)*>(nullptr), "freeaddrinfo");
  if (find != nullptr && free != nullptr) {
    const addrinfo request = tcp_request();
    addrinfo* list = nullptr;
    return find(host.c_str(), std::to_string(port).c_str(), &request, &list) == 0 ? copy_addresses(list, free)
                                                                                  : std::vector<Address>{};
  }
  // Windows before XP: only IPv4.
  std::vector<Address> out;
  const auto add = [&](const void* ip) {
    Address address;
    auto& data = reinterpret_cast<sockaddr_in&>(address.data);
    data.sin_family = AF_INET;
    data.sin_port = htons(static_cast<u_short>(port));
    std::memcpy(&data.sin_addr, ip, sizeof data.sin_addr);
    address.size = sizeof data;
    out.push_back(address);
  };
  if (const unsigned long number = inet_addr(host.c_str()); number != INADDR_NONE) {
    add(&number);
  } else if (const hostent* entry = gethostbyname(host.c_str()); entry != nullptr) {
    for (char** ip = entry->h_addr_list; *ip != nullptr; ++ip) {
      add(*ip);
    }
  }
  return out;
}

void run_in_thread(std::function<void()> function) {
  auto* copy = new std::function<void()>(std::move(function));
  DWORD id;  // Windows 95 does not accept a null pointer here.
  const HANDLE thread = CreateThread(nullptr, 0, thread_main, copy, 0, &id);
  if (thread == nullptr) {
    thread_main(copy);
  } else {
    CloseHandle(thread);
  }
}

Handle make_socket(int family) {
  const Handle made = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
  if (made != kNoSocket) {
    do_not_wait(made);
    set_options(made);
  }
  return made;
}

void send_messages(Handle socket, void* window, unsigned message) {
  if (window != nullptr) {
    WSAAsyncSelect(socket, static_cast<HWND>(window), message, FD_CONNECT | FD_ACCEPT | FD_READ | FD_WRITE | FD_CLOSE);
  }
}

void continue_messages(Handle, void*, unsigned) {}
void close_socket(Handle socket) { closesocket(socket); }
int last_error() { return WSAGetLastError(); }
bool is_waiting(int error) { return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS; }

std::string error_text(int error) {
  // Windows 95 has no texts for the Winsock errors. These are the usual ones.
  switch (error) {
    case WSAECONNREFUSED: return "The host refused the connection.";
    case WSAETIMEDOUT: return "The host did not answer.";
    case WSAENETUNREACH:
    case WSAEHOSTUNREACH: return "There is no route to the host.";
    case WSAEADDRINUSE: return "A different program uses the port.";
    case WSAECONNRESET:
    case WSAECONNABORTED: return "The connection was lost.";
    default: return "Network error " + std::to_string(error) + ".";
  }
}

#else

static SocketWatcher watcher = nullptr;

bool start() { return true; }

std::vector<Address> find_addresses(const std::string& host, int port) {
#ifdef __MSDOS__
  // The start of the network can take many seconds. Do it here, because this
  // function has its own thread. The other sessions wait for the result.
  static std::mutex mutex;
  if (const std::scoped_lock lock(mutex); dosnet_init() != 0) {
    return {};
  }
#endif
  const addrinfo request = tcp_request();
  addrinfo* list = nullptr;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &request, &list) != 0) {
    return {};
  }
  return copy_addresses(list, freeaddrinfo);
}

void run_in_thread(std::function<void()> function) { std::thread(std::move(function)).detach(); }

Handle make_socket(int family) {
  const Handle made = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
  if (made != kNoSocket) {
    do_not_wait(made);
    set_options(made);
  }
  return made;
}

void send_messages(Handle, void*, unsigned) {}  // The socket has no connection yet.
void continue_messages(Handle socket, void* window, unsigned message) {
  if (watcher != nullptr && window != nullptr) {
    watcher(socket, window, message);
  }
}
void close_socket(Handle socket) {
  if (watcher != nullptr) {
    watcher(socket, nullptr, 0);
  }
  ::close(socket);
}
int last_error() { return errno; }
bool is_waiting(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == EINPROGRESS; }
std::string error_text(int error) {
  return error == ECONNREFUSED ? "The host refused the connection."
         : error == EADDRINUSE ? "A different program uses the port."
                               : std::string(std::strerror(error)) + ".";
}

#endif

}  // namespace openpcomm::sockets

namespace openpcomm {

#ifdef _WIN32
void set_socket_watcher(SocketWatcher) {}
#else
void set_socket_watcher(SocketWatcher watcher) { sockets::watcher = watcher; }
#endif

}  // namespace openpcomm
