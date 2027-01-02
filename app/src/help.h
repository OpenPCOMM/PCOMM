// SPDX-License-Identifier: AGPL-3.0-only
// The help of the program. The pages are in the directory help.
#pragma once

#include <afxwin.h>

#include <string>
#include <string_view>
#include <vector>

#include "dialog.h"

namespace openpcomm {

/// One page of the help.
struct HelpPage {
  std::string_view name;  ///< The name of the file without its extension.
  UINT dialog = 0;        ///< The dialog that the page is for, or 0.
  std::string_view title;
  std::string_view text;  ///< In UTF-8, with the line ends of Windows.
};

/// Return all pages, in the order of the list.
const std::vector<HelpPage>& help_pages();
/// Return the page for a dialog, or nullptr.
/// @param dialog  The number of the dialog in the resources.
const HelpPage* help_page(UINT dialog);
/// Return the page with a name, or nullptr.
const HelpPage* help_page(std::string_view name);

/// Shows the pages. The window can stay open while the user works in a
/// dialog or in a session.
class HelpWindow : public Dialog {
 public:
  /// Show a page in the window of the program for the help.
  static void show(const HelpPage& page);
  /// Close the window before the program stops.
  static void close();

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override {}
  void OnCancel() override;
  afx_msg void OnFind();
  afx_msg void OnPage();
  DECLARE_MESSAGE_MAP()

 private:
  static HelpWindow& window();
  CListBox& list();
  void fill(const HelpPage* selected);

  HWND user_ = nullptr;  ///< The window that gets the input again after the help.
};

}  // namespace openpcomm
