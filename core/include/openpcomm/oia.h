// SPDX-License-Identifier: AGPL-3.0-only
// The text of the operator information area (OIA). Each program uses it.
#pragma once

#include <string>

#include "openpcomm/keyboard.h"
#include "openpcomm/translation.h"

namespace openpcomm {

/// Return the text of the OIA, without the cursor position.
/// @param info      The information of the session.
/// @param keyboard  The type of keyboard of the session.
/// @param language  The language of the words. Without it, they are English.
std::string oia_text(const OperatorInfo& info, KeyboardType keyboard, const Translation& language = {});

}  // namespace openpcomm
