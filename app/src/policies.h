// SPDX-License-Identifier: AGPL-3.0-only
// The policies of an administrator for the windows of the program.
#pragma once

#include <afxwin.h>

#include "openpcomm/policies.h"

namespace openpcomm {

/// Return the policies for this user. The program reads them one time. On
/// Windows they are in the registry, and the values for the computer have
/// priority. Other systems have a file that only an administrator can write.
const Policies& policies();

/// Return the lock for a command of a menu or of a button, or Lock::None.
/// @param id  The number of the command.
Lock lock_of_command(UINT id);

/// Add the policies to a class of windows. A command with a lock does
/// nothing, and its menu item and button are not available.
/// @tparam Base  The class of the window.
template <class Base>
class WithPolicies : public Base {
 public:
  using Base::Base;

  BOOL OnCmdMsg(UINT id, int code, void* extra, AFX_CMDHANDLERINFO* info) override {
    const bool is_question = static_cast<UINT>(code) == CN_UPDATE_COMMAND_UI;
    if ((is_question || code == CN_COMMAND) && policies().locks(lock_of_command(id))) {
      if (is_question) {
        static_cast<CCmdUI*>(extra)->Enable(FALSE);
      }
      return TRUE;
    }
    return Base::OnCmdMsg(id, code, extra, info);
  }
};

}  // namespace openpcomm
