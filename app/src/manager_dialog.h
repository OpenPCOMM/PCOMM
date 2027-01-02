// SPDX-License-Identifier: AGPL-3.0-only
// The session manager.
#pragma once

#include <afxwin.h>

#include <vector>

#include "dialog.h"
#include "policies.h"

namespace openpcomm {

/// Shows the profiles in a folder and the active sessions. It starts one
/// session or a group of sessions. It is the main window of the program.
class ManagerDialog : public WithPolicies<Dialog> {
 public:
  /// Make the window. It does not show yet.
  BOOL create();
  /// Read the folder and the list of the sessions again.
  void refresh();
  /// Return the title. It is the same in all languages, because a second
  /// start of the program looks for it.
  static const TCHAR* title() { return _T("OpenPCOMM Session Manager"); }

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override {}
  void OnCancel() override;
  afx_msg void OnNew();
  afx_msg void OnStart();
  afx_msg void OnChangeFolder();
  afx_msg void OnShow();
  afx_msg void OnStop();
  afx_msg void OnSaveGroup();
  afx_msg void OnSelection();
  afx_msg BOOL OnCopyData(CWnd* sender, COPYDATASTRUCT* data);
  afx_msg void OnExit();
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& list(int id) { return *static_cast<CListBox*>(GetDlgItem(id)); }
  std::vector<int> selection(int id);
  std::vector<class SessionFrame*> selected_sessions();
};

}  // namespace openpcomm
