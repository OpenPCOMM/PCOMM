// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session_factory.h"

#ifndef OPENPCOMM_SESSION_LIBRARY
namespace openpcomm {

std::unique_ptr<Session> make_session(const Profile& profile) {
  return profile.make_session();
}

}  // namespace openpcomm
#endif
