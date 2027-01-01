// SPDX-License-Identifier: AGPL-3.0-only
// The socket of a TCP connection.
#pragma once

#include "openpcomm/tcp_link.h"
#include "socket_api.h"

namespace openpcomm {

/// The socket of a connection that this side or the other side starts.
class TcpLink::Socket : public sockets::Owner {
 public:
  /// @param family  AF_INET or AF_INET6.
  explicit Socket(int family) : Owner(sockets::make_socket(family)) {}
  /// @param accepted  A socket that has a connection.
  explicit Socket(sockets::Accepted accepted) : Owner(accepted.handle) {}
};

}  // namespace openpcomm
