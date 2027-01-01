// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

namespace openpcomm {

/// Get a window message when a socket has data. Windows does this itself, thus
/// the function has an effect only on other systems.
void watch_sockets();

}  // namespace openpcomm
