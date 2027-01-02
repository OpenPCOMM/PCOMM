// SPDX-License-Identifier: AGPL-3.0-only
// The name and version of the program.
#pragma once

namespace openpcomm {

/// The version of OpenPCOMM, as text. Keep it the same as in CMakeLists.txt.
inline constexpr char kVersion[] = "1.0.0";

/// Return the version of the library that the program is linked with.
const char* version();

}  // namespace openpcomm
