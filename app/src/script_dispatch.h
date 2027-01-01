// SPDX-License-Identifier: AGPL-3.0-only
// Gives the script objects to COM. Only Windows has this file.
#pragma once

#ifdef _WIN32

#include <windows.h>

#include <oleauto.h>

#include <memory>
#include <string>
#include <string_view>

#include "openpcomm/script.h"

namespace openpcomm {

/// Return a text for COM. The caller deletes it.
BSTR to_bstr(std::string_view text);
/// Return the text of a COM text, which can be a null pointer.
std::string from_bstr(BSTR text);

/// Return an object as a COM object. The caller has one reference.
IDispatch* make_dispatch(std::shared_ptr<ScriptObject> object);
/// Return the number of the COM objects that programs and scripts have.
int dispatch_count();

/// Return the type library in this program, or a null pointer. The caller
/// does not have a reference.
ITypeLib* type_library();

}  // namespace openpcomm

#endif
