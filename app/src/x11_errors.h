// SPDX-License-Identifier: AGPL-3.0-only
// The errors of the X server, on Linux.
#pragma once

namespace openpcomm {

/// Continue after an error of the X server. Without this, the X library stops
/// the program. Call the function before the first window. It does nothing on
/// other systems and on a computer without the X library.
void ignore_x11_errors();

}  // namespace openpcomm
