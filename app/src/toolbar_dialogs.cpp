// SPDX-License-Identifier: AGPL-3.0-only
#include "toolbar_dialogs.h"

#include "language.h"

#include <algorithm>
#include <utility>

#include "session_toolbar.h"
#include "text.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// ToolbarSetupDialog

BEGIN_MESSAGE_MAP(ToolbarSetupDialog, ActionFileDialog)
  ON_LBN_SELCHANGE(IDC_TOOLBAR_ITEMS, OnSelectItem)
  ON_LBN_DBLCLK(IDC_TOOLBAR_PARTS, OnAddPart)
  ON_BN_CLICKED(IDC_TOOLBAR_ADD_PART, OnAddPart)
  ON_BN_CLICKED(IDC_TOOLBAR_ADD_ACTION, OnAddAction)
  ON_BN_CLICKED(IDC_ASSIGN, OnChange)
  ON_COMMAND_RANGE(IDC_TOOLBAR_UP, IDC_TOOLBAR_DOWN, OnMove)
  ON_BN_CLICKED(IDC_TOOLBAR_DELETE, OnDelete)
END_MESSAGE_MAP()

ToolbarSetupDialog::ToolbarSetupDialog(Profile& profile, CString folder, CWnd* parent)
    : ActionFileDialog(IDD_TOOLBAR_SETUP, profile, profile.appearance.toolbar_file, _T("bar"), std::move(folder), parent) {}

BOOL ToolbarSetupDialog::OnInitDialog() {
  for (int i = 0; i < kToolbarParts; ++i) {
    list(IDC_TOOLBAR_PARTS).AddString(toolbar_text(static_cast<ToolbarPart>(i)));
  }
  list(IDC_TOOLBAR_PARTS).SetCurSel(0);
  return ActionFileDialog::OnInitDialog();
}

bool ToolbarSetupDialog::use(const IniFile* file) {
  const auto layout = file != nullptr ? ToolbarLayout::read(*file, keyboard()) : ToolbarLayout::standard();
  layout_ = layout.value_or(layout_);
  return layout.has_value();
}

/// Return the selected button if it has an action of the user, or nullptr.
ActionButton* ToolbarSetupDialog::selected_button() {
  return selected() < 0 ? nullptr : std::get_if<ActionButton>(&layout_.items[static_cast<std::size_t>(selected())]);
}

/// Show all items.
/// @param select  The number of the item to select.
void ToolbarSetupDialog::show_items(int select) {
  CListBox& items = list(IDC_TOOLBAR_ITEMS);
  items.SetRedraw(FALSE);
  items.ResetContent();
  for (const ToolbarItem& item : layout_.items) {
    items.AddString(toolbar_text(item));
  }
  items.SetCurSel(std::min(select, items.GetCount() - 1));
  items.SetRedraw(TRUE);
  items.Invalidate();
  OnSelectItem();
}

void ToolbarSetupDialog::OnSelectItem() {
  const ActionButton* button = selected_button();
  SetDlgItemText(IDC_KEYPAD_LABEL, button != nullptr ? utf8_to_window(button->label) : CString());
  show_action(button != nullptr ? &button->action : nullptr);
  const int count = static_cast<int>(layout_.items.size());
  GetDlgItem(IDC_ASSIGN)->EnableWindow(button != nullptr);
  GetDlgItem(IDC_TOOLBAR_UP)->EnableWindow(selected() > 0);
  GetDlgItem(IDC_TOOLBAR_DOWN)->EnableWindow(selected() >= 0 && selected() + 1 < count);
  GetDlgItem(IDC_TOOLBAR_DELETE)->EnableWindow(selected() >= 0);
  for (const int id : {IDC_TOOLBAR_ADD_PART, IDC_TOOLBAR_ADD_ACTION}) {
    GetDlgItem(id)->EnableWindow(count < ToolbarLayout::kMaxItems);
  }
}

/// Put an item after the selected one.
void ToolbarSetupDialog::insert(ToolbarItem item) {
  // A double click can also add an item.
  if (layout_.items.size() < ToolbarLayout::kMaxItems) {
    const int place = selected() + 1;
    layout_.items.insert(layout_.items.begin() + place, std::move(item));
    show_items(place);
  }
}

/// Return the button of the controls.
/// @return No value if it has no function. Then the user sees a message.
std::optional<ActionButton> ToolbarSetupDialog::read_button() {
  auto action = read_action();
  if (!action) {
    return std::nullopt;
  }
  if (std::holds_alternative<std::monostate>(*action)) {
    MessageBox(tr("Select a function for the button."), tr("Tool Bar Setup"), MB_ICONINFORMATION);
    return std::nullopt;
  }
  CString label;
  GetDlgItemText(IDC_KEYPAD_LABEL, label);
  return ActionButton{window_to_utf8(label), std::move(*action), {}};
}

void ToolbarSetupDialog::OnAddPart() { insert(static_cast<ToolbarPart>(list(IDC_TOOLBAR_PARTS).GetCurSel())); }

void ToolbarSetupDialog::OnAddAction() {
  if (auto button = read_button()) {
    insert(std::move(*button));
  }
}

void ToolbarSetupDialog::OnChange() {
  if (auto button = read_button()) {
    *selected_button() = std::move(*button);
    show_items(selected());
  }
}

void ToolbarSetupDialog::OnMove(UINT id) {
  const int from = selected(), to = from + (id == IDC_TOOLBAR_UP ? -1 : 1);
  std::swap(layout_.items[static_cast<std::size_t>(from)], layout_.items[static_cast<std::size_t>(to)]);
  show_items(to);
}

void ToolbarSetupDialog::OnDelete() {
  const int place = selected();
  layout_.items.erase(layout_.items.begin() + place);
  show_items(place);
}

// ---------------------------------------------------------------------------
// ToolbarStyleDialog

BOOL ToolbarStyleDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  CheckRadioButton(IDC_TOOLBAR_BOTH, IDC_TOOLBAR_TEXT,
                   IDC_TOOLBAR_BOTH + static_cast<int>(profile_.appearance.toolbar_style));
  return TRUE;
}

void ToolbarStyleDialog::OnOK() {
  profile_.appearance.toolbar_style =
      static_cast<ToolbarStyle>(GetCheckedRadioButton(IDC_TOOLBAR_BOTH, IDC_TOOLBAR_TEXT) - IDC_TOOLBAR_BOTH);
  CDialog::OnOK();
}

}  // namespace openpcomm
