// SPDX-License-Identifier: AGPL-3.0-only
// The differences between the socket functions of Windows and POSIX.
//
// The program links with wsock32, which each version of Windows has. It
// loads getaddrinfo when it runs, because Windows before XP does not have it.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#endif

namespace openpcomm::sockets {

#ifdef _WIN32
using Handle = SOCKET;
inline constexpr Handle kNoSocket = INVALID_SOCKET;
#else
using Handle = int;
inline constexpr Handle kNoSocket = -1;
#endif

/// The address of a host and its port.
struct Address {
  sockaddr_storage data{};
  int size = 0;
};

/// Start the socket functions. The program must call this before the others.
/// @return False if the computer has no TCP/IP.
bool start();
/// Find the addresses of a host. This function waits for the name server.
/// @param host  The name or the address.
/// @param port  The TCP port.
/// @return The addresses in the order to try them. Empty if there are none.
std::vector<Address> find_addresses(const std::string& host, int port);
/// The result of a thread that looks for the addresses of a host.
struct Lookup {
  std::atomic<bool> done = false;
  std::vector<Address> addresses;  ///< Read it only after done.
};
/// Look for the addresses of a host in a thread.
/// @param host  The name or the address.
/// @param port  The TCP port.
std::shared_ptr<Lookup> start_lookup(const std::string& host, int port);
/// Return the address of a different port of the same computer.
Address with_port(Address address, int port);
/// Run a function in its own thread. Nothing waits for its end.
void run_in_thread(std::function<void()> function);

/// Make a TCP socket that does not wait.
/// @param family  AF_INET or AF_INET6.
/// @return kNoSocket if there is an error.
Handle make_socket(int family);
/// Make a UDP socket that does not wait, and give it a port.
/// @param family  AF_INET or AF_INET6.
/// @param port    The port of this computer.
/// @return kNoSocket if there is an error, for example if a different
///         program uses the port. Refer to last_error().
Handle make_datagram_socket(int family, int port);
/// Make a TCP socket that accepts connections, and does not wait.
/// @param family  AF_INET or AF_INET6.
/// @param port    The port of this computer.
/// @return kNoSocket if there is an error.
Handle make_listener(int family, int port);
/// Accept a connection, if there is one.
/// @param listener  The socket of make_listener().
/// @param source    Gets the address of the other computer.
/// @return A socket that does not wait, or kNoSocket.
Handle accept_socket(Handle listener, Address& source);
/// A socket that has a connection.
struct Accepted {
  Handle handle;
};

/// Return true if two addresses are the same computer. The ports can be
/// different.
bool is_same_computer(const Address& left, const Address& right);
/// Return the network address, without the port.
Bytes address_bytes(const Address& address);
/// Return the address that this computer uses for a different computer.
Address own_address(const Address& other);

/// Ask for a window message after each event of a socket.
/// @param socket   The socket.
/// @param window   The HWND, or nullptr for no messages.
/// @param message  The number of the message.
void send_messages(Handle socket, void* window, unsigned message);
/// Ask for the next message, after the program read all data of a socket.
/// Windows does this itself. The parameters are those of send_messages().
void continue_messages(Handle socket, void* window, unsigned message);
/// Close a socket.
void close_socket(Handle socket);
/// Owns one socket and closes it.
class Owner {
 public:
  explicit Owner(Handle handle) : handle_(handle) {}
  ~Owner() {
    if (handle_ != kNoSocket) {
      close_socket(handle_);
    }
  }
  Owner(const Owner&) = delete;
  Owner& operator=(const Owner&) = delete;
  Handle get() const { return handle_; }

 private:
  Handle handle_;
};

/// Return the code of the last error.
int last_error();
/// Return true if a code tells that the function needs more time.
bool is_waiting(int error);
/// Return the text for an error code.
std::string error_text(int error);

}  // namespace openpcomm::sockets
