// SPDX-License-Identifier: AGPL-3.0-only
// Window messages for sockets on a system other than Windows.
#include "socket_watcher.h"

#ifndef _WIN32

#include <afxwin.h>
#include <winsock2.h>

#include "openpcomm/tcp_link.h"

namespace openpcomm {

void watch_sockets() {
  set_socket_watcher([](int socket, void* window, unsigned message) {
    // Each call permits one more message for the socket.
    ::WSAAsyncSelect(socket, static_cast<HWND>(window), message, window == nullptr ? 0 : FD_READ | FD_CLOSE);
  });
}

}  // namespace openpcomm

#else

namespace openpcomm {
void watch_sockets() {}
}  // namespace openpcomm

#endif
