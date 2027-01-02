// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the window of a session.
#pragma once

#include "dialogs.h"
#include "openpcomm/window_views.h"

namespace openpcomm {

/// The title, the icon and the parts of the window.
class WindowSetupDialog : public ProfileDialog {
 public:
  /// @param profile  The profile to show and to change.
  /// @param folder   The folder for an icon file without a path.
  /// @param parent   The owner window.
  WindowSetupDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnBrowse();
  DECLARE_MESSAGE_MAP()

 private:
  CString folder_;
};

/// The host for a connection without a change of the other parameters.
class QuickConnectDialog : public ProfileDialog {
 public:
  QuickConnectDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The names of the saved views.
class ViewSetupDialog : public Dialog {
 public:
  /// @param parent  The owner window.
  explicit ViewSetupDialog(CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  afx_msg void OnSave();
  afx_msg void OnShow();
  afx_msg void OnDelete();
  afx_msg void OnSelection();
  DECLARE_MESSAGE_MAP()

 private:
  void show_names(const std::string& selected);
  std::string name();
};

}  // namespace openpcomm
