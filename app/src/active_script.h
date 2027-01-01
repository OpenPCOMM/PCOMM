// SPDX-License-Identifier: AGPL-3.0-only
// The script languages of Windows, for example VBScript.
#pragma once

#include <afxwin.h>

#include <memory>

#include "script_runner.h"

namespace openpcomm {

/// Make an object that runs a script with a language of Windows. The name of
/// the language in the script selects it.
/// @param window  The owner of the message boxes of the script.
std::unique_ptr<ScriptEngine> make_active_script(CWnd& window);

}  // namespace openpcomm
