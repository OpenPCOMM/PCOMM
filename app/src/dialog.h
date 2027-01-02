// SPDX-License-Identifier: AGPL-3.0-only
// The base of all dialogs of the program.
#pragma once

#include <afxwin.h>

#include <string>

namespace openpcomm {

/// A dialog in the language of the program. The resources have the English
/// text. OnInitDialog() translates it, and makes the dialog wider if the
/// text needs more space. If the help has a page for the dialog, the dialog
/// gets a button for it, and the key F1 also shows the page.
class Dialog : public CDialog {
 public:
  using CDialog::CDialog;

 protected:
  BOOL OnInitDialog() override;
  BOOL OnCommand(WPARAM wparam, LPARAM lparam) override;
  BOOL PreTranslateMessage(MSG* message) override;

 private:
  void show_help();
  void add_help_button();
  std::string misfit(int percent);
  std::string without_name();
  void widen(int percent);

  friend std::string check_dialogs(UINT first, UINT last);
};

/// Make each dialog in each language, and look for texts without sufficient
/// space. Also look for controls that a screen reader cannot name, or that
/// the keyboard cannot select. The tests use this function.
/// @param first  The number of the first dialog in the resources.
/// @param last   The number of the last dialog in the resources.
/// @return One line for each such text, or an empty text.
std::string check_dialogs(UINT first, UINT last);

}  // namespace openpcomm
