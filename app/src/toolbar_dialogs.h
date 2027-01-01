// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the toolbar.
#pragma once

#include <afxwin.h>

#include "pointer_dialogs.h"
#include "openpcomm/toolbar_layout.h"

namespace openpcomm {

/// Adds, moves and deletes the buttons of the toolbar.
class ToolbarSetupDialog : public ActionFileDialog {
 public:
  ToolbarSetupDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  IniFile content() const override { return layout_.to_file(keyboard()); }
  bool use(const IniFile* file) override;
  void show_values() override { show_items(0); }
  afx_msg void OnSelectItem();
  afx_msg void OnAddPart();
  afx_msg void OnAddAction();
  afx_msg void OnChange();
  afx_msg void OnMove(UINT id);
  afx_msg void OnDelete();
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& list(int id) { return *static_cast<CListBox*>(GetDlgItem(id)); }
  int selected() { return list(IDC_TOOLBAR_ITEMS).GetCurSel(); }
  ActionButton* selected_button();
  void show_items(int select);
  void insert(ToolbarItem item);
  std::optional<ActionButton> read_button();

  ToolbarLayout layout_;
};

/// Selects what the buttons of the toolbar show.
class ToolbarStyleDialog : public ProfileDialog {
 public:
  ToolbarStyleDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_TOOLBAR_STYLE, profile, parent) {}

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

}  // namespace openpcomm
