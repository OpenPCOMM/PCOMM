// SPDX-License-Identifier: AGPL-3.0-only
// Makes the sessions for the program with windows.
#pragma once

#include <memory>

#include "openpcomm/profile.h"
#include "openpcomm/session.h"

namespace openpcomm {

/// Make the session for a window. The program has this function, or a library
/// with different sessions. CMake selects it with OPENPCOMM_SESSION_LIBRARY.
/// @param profile  The settings.
std::unique_ptr<Session> make_session(const Profile& profile);

}  // namespace openpcomm
