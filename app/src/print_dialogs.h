// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the printer and the page.
#pragma once

#include <afxwin.h>

#include "dialogs.h"

namespace openpcomm {

/// Selects where the pages go.
class PrinterSetupDialog : public ProfileDialog {
 public:
  /// @param profile  The settings of the session.
  /// @param folder   The folder for a file without a path.
  /// @param parent   The owner window.
  PrinterSetupDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnTarget();
  afx_msg void OnBrowse();
  afx_msg void OnBrowseDefinition();
  DECLARE_MESSAGE_MAP()

 private:
  PrintSettings::Target target() const;

  CString folder_;
};

/// Changes the page setup for text.
class PageSetupDialog : public ProfileDialog {
 public:
  PageSetupDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnStandard() { show(PageSetup{}); }
  DECLARE_MESSAGE_MAP()

 private:
  void show(const PageSetup& page);
};

/// Changes how a picture of the screen prints.
class PictureSetupDialog : public ProfileDialog {
 public:
  PictureSetupDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

}  // namespace openpcomm
