// SPDX-License-Identifier: AGPL-3.0-only
// The sign-on with the network account of the user (Kerberos).
#pragma once

#include <string>

namespace openpcomm {

/// The result of a request for a ticket.
struct KerberosTicket {
  std::string data;   ///< The ticket, or an empty text if there is an error.
  std::string error;  ///< A sentence for the user.
};

/// Get a ticket for a service from Windows. The user signed on to Windows
/// with an account of the network. Thus there is no question for a password.
/// @param service  The name of the service, for example krbsrv400 for an
///                 IBM i host (RFC 4777, section 6).
/// @param host     The name of the host. A name without a domain gets the
///                 domain from the name server.
KerberosTicket kerberos_ticket(const std::string& service, const std::string& host);

}  // namespace openpcomm
