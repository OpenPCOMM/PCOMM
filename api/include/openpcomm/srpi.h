// SPDX-License-Identifier: AGPL-3.0-only
// SRPI: requests to servers of the host.
#pragma once

#include <cstdint>
#include <string_view>

#include "openpcomm/api_client.h"

namespace openpcomm {

/// The codes of SRPI that this program uses.
enum SrpiCode : std::uint32_t {
  kSrpiNotStarted = 0x01000402,   ///< The host has no program that accepts requests.
  kSrpiNoEmulator = 0x0100040c,
  kSrpiNoSession = 0x01000410,    ///< No 3270 display session has a connection.
  kSrpiTransferRuns = 0x01000414,
  kSrpiBadServer = 0x01000608,
};

/// Find the session for a request.
///
/// The public manuals do not give the format of the requests between the
/// emulator and the host. Thus the program cannot start the service on the
/// host, and the best result is kSrpiNotStarted.
/// @param server  The name of the server: 8 characters with blanks at the end.
std::uint32_t route_srpi(ApiClient& client, std::string_view server);

}  // namespace openpcomm
