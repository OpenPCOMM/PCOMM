// SPDX-License-Identifier: AGPL-3.0-only
#include "pointer_dialogs.h"

#include <afxdlgs.h>

#include <algorithm>
#include <utility>

#include "text.h"

namespace openpcomm {

namespace {

/// Return the functions of a keyboard, from KeyboardSet.
int set_of(KeyboardType type) {
  return type == KeyboardType::KeyboardVt ? kOnVt : type == KeyboardType::Keyboard5250 ? kOn5250 : kOn3270;
}

/// The check boxes of the hotspots.
constexpr std::pair<int, bool HotspotSettings::*> kHotspots[] = {
    {IDC_HOTSPOT_SHOW, &HotspotSettings::show},     {IDC_HOTSPOT_URL, &HotspotSettings::url},
    {IDC_HOTSPOT_KEYS, &HotspotSettings::keys},     {IDC_HOTSPOT_MACROS, &HotspotSettings::macros},
    {IDC_HOTSPOT_WORDS, &HotspotSettings::words},   {IDC_HOTSPOT_ENTER, &HotspotSettings::enter}};

}  // namespace

// ---------------------------------------------------------------------------
// ActionFileDialog

BEGIN_MESSAGE_MAP(ActionFileDialog, ActionDialog)
  ON_BN_CLICKED(IDC_SETUP_OPEN, OnOpen)
  ON_BN_CLICKED(IDC_SETUP_SAVE, OnSaveAs)
  ON_BN_CLICKED(IDC_SETUP_STANDARD, OnStandard)
END_MESSAGE_MAP()

ActionFileDialog::ActionFileDialog(UINT id, Profile& profile, std::string& file, CString extension, CString folder,
                                   CWnd* parent)
    : ActionDialog(id, set_of(keyboard_of(profile.type)), parent), profile_(profile), file_(file),
      extension_(std::move(extension)), folder_(std::move(folder)) {}

BOOL ActionFileDialog::OnInitDialog() {
  ActionDialog::OnInitDialog();
  use(nullptr);
  last_ = content().text();
  if (file_.empty() || !load(to_window(file_))) {
    show_file();
    show_values();
  }
  return TRUE;
}

/// Show an error in the name of the dialog.
void ActionFileDialog::show_error(const CString& text) {
  CString title;
  GetWindowText(title);
  MessageBox(text, title, MB_ICONEXCLAMATION);
}

/// Show the name of the file.
void ActionFileDialog::show_file() {
  SetDlgItemText(IDC_SETUP_FILE, path_.IsEmpty() ? CString(_T("Standard")) : path_);
}

/// Use a file.
/// @return False if there is an error. Then the values do not change.
bool ActionFileDialog::load(const CString& path) {
  const auto text = read_file(with_folder(path, folder_));
  const IniFile file = text ? IniFile(*text) : IniFile();
  if (!text || !use(&file)) {
    show_error((text ? _T("A different program made the file ") : _T("The program cannot read the file ")) + path + _T("."));
    return false;
  }
  path_ = path;
  last_ = content().text();
  show_file();
  show_values();
  return true;
}

/// Write the values to a file.
/// @param ask  Ask for the name. The first time, the function always asks.
/// @return False if the user stops, or if there is an error.
bool ActionFileDialog::save(bool ask) {
  CString path = path_;
  if (ask || path.IsEmpty()) {
    CFileDialog dialog(FALSE, extension_, path.IsEmpty() ? nullptr : static_cast<LPCTSTR>(path),
                       OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
                       _T("Files (*.") + extension_ + _T(")|*.") + extension_ + _T("||"), this);
    dialog.m_ofn.lpstrInitialDir = folder_;
    if (dialog.DoModal() != IDOK) {
      return false;
    }
    path = dialog.GetPathName();
  }
  const std::string text = content().text();
  if (!write_file(with_folder(path, folder_), text)) {
    show_error(_T("The program cannot write the file ") + path + _T("."));
    return false;
  }
  path_ = path;
  last_ = text;
  show_file();
  return true;
}

void ActionFileDialog::OnOpen() {
  CFileDialog dialog(TRUE, extension_, nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
                     _T("Files (*.") + extension_ + _T(")|*.") + extension_ + _T("||"), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    load(dialog.GetPathName());
  }
}

void ActionFileDialog::OnStandard() {
  use(nullptr);
  path_.Empty();
  last_ = content().text();
  show_file();
  show_values();
}

void ActionFileDialog::OnOK() {
  if (content().text() != last_ && !save(false)) {
    return;
  }
  file_ = from_window(path_);
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// KeypadSetupDialog

BEGIN_MESSAGE_MAP(KeypadSetupDialog, ActionFileDialog)
  ON_CBN_SELCHANGE(IDC_KEYPAD_PAD, OnPad)
  ON_CBN_SELCHANGE(IDC_KEYPAD_ROWS, OnSize)
  ON_CBN_SELCHANGE(IDC_KEYPAD_COLUMNS, OnSize)
  ON_BN_CLICKED(IDC_ASSIGN, OnAssign)
  ON_BN_CLICKED(IDC_KEYPAD_COLOR, OnColor)
  ON_BN_CLICKED(IDC_KEYPAD_USUAL_COLOR, OnUsualColor)
END_MESSAGE_MAP()

KeypadSetupDialog::KeypadSetupDialog(Profile& profile, CString folder, CWnd* parent)
    : ActionFileDialog(IDD_KEYPAD_SETUP, profile, profile.pointer.keypad_file, _T("pmp"), std::move(folder), parent) {}

BOOL KeypadSetupDialog::OnInitDialog() {
  const auto fill = [this](int id, const TCHAR* format, int count) {
    for (int i = 1; i <= count; ++i) {
      CString text;
      text.Format(format, i);
      combo(id).AddString(text);
    }
  };
  fill(IDC_KEYPAD_PAD, _T("Pad %d"), Keypad::kPads);
  fill(IDC_KEYPAD_ROWS, _T("%d"), Keypad::kMaxRows);
  fill(IDC_KEYPAD_COLUMNS, _T("%d"), Keypad::kMaxColumns);
  combo(IDC_KEYPAD_PAD).SetCurSel(0);
  if (!replace_control(grid_, *this, IDC_KEYPAD_PICTURE)) {
    EndDialog(IDCANCEL);
    return TRUE;
  }
  grid_.set_click_handler([this](int) { show_button(); });
  return ActionFileDialog::OnInitDialog();
}

bool KeypadSetupDialog::use(const IniFile* file) {
  const auto keypad = file != nullptr ? Keypad::read(*file, keyboard()) : Keypad::standard(keyboard());
  keypad_ = keypad.value_or(keypad_);
  return keypad.has_value();
}

void KeypadSetupDialog::show_values() {
  combo(IDC_KEYPAD_ROWS).SetCurSel(keypad_.rows - 1);
  combo(IDC_KEYPAD_COLUMNS).SetCurSel(keypad_.columns - 1);
  grid_.show(keypad_.pads[pad_], keypad_.columns);
  show_button();
}

/// Show the values of the selected button.
void KeypadSetupDialog::show_button() {
  SetDlgItemText(IDC_KEYPAD_LABEL, utf8_to_window(button().label));
  show_action(&button().action);
  GetDlgItem(IDC_KEYPAD_USUAL_COLOR)->EnableWindow(button().color.has_value());
}

void KeypadSetupDialog::OnPad() {
  pad_ = combo(IDC_KEYPAD_PAD).GetCurSel();
  show_values();
}

void KeypadSetupDialog::OnSize() {
  keypad_.resize(combo(IDC_KEYPAD_ROWS).GetCurSel() + 1, combo(IDC_KEYPAD_COLUMNS).GetCurSel() + 1);
  show_values();
}

void KeypadSetupDialog::OnAssign() {
  if (auto action = read_action()) {
    CString label;
    GetDlgItemText(IDC_KEYPAD_LABEL, label);
    button().label = window_to_utf8(label);
    button().action = std::move(*action);
    show_values();
  }
}

void KeypadSetupDialog::OnColor() {
  const std::uint32_t old = button().color.value_or(0xc0c0c0);
  CColorDialog dialog(RGB(old >> 16 & 0xff, old >> 8 & 0xff, old & 0xff), CC_FULLOPEN, this);
  if (dialog.DoModal() == IDOK) {
    const COLORREF color = dialog.GetColor();
    button().color = static_cast<std::uint32_t>(GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color));
    show_values();
  }
}

void KeypadSetupDialog::OnUsualColor() {
  button().color.reset();
  show_values();
}

// ---------------------------------------------------------------------------
// MouseSetupDialog

BEGIN_MESSAGE_MAP(MouseSetupDialog, ActionFileDialog)
  ON_LBN_SELCHANGE(IDC_CLICKS, OnSelectClick)
  ON_BN_CLICKED(IDC_ASSIGN, OnAssign)
END_MESSAGE_MAP()

MouseSetupDialog::MouseSetupDialog(Profile& profile, CString folder, CWnd* parent)
    : ActionFileDialog(IDD_MOUSE_SETUP, profile, profile.pointer.mouse_file, _T("mmp"), std::move(folder), parent) {}

BOOL MouseSetupDialog::OnInitDialog() {
  int tab = 104;  // In units of the dialog.
  clicks().SetTabStops(1, &tab);
  CheckDlgButton(IDC_LIGHT_PEN, profile_.pointer.light_pen);
  // A VT display has no fields.
  GetDlgItem(IDC_LIGHT_PEN)->EnableWindow(keyboard() != KeyboardType::KeyboardVt);
  return ActionFileDialog::OnInitDialog();
}

bool MouseSetupDialog::use(const IniFile* file) {
  const auto map = file != nullptr ? MouseMap::read(*file, keyboard()) : MouseMap();
  map_ = map.value_or(map_);
  return map.has_value();
}

void MouseSetupDialog::show_values() {
  const int selected = std::max(clicks().GetCurSel(), 0);
  clicks().ResetContent();
  for (const MouseClick& click : MouseMap::clicks()) {
    const Action* action = map_.find(click);
    clicks().AddString(utf8_to_window(MouseMap::name(click) + "\t" + (action != nullptr ? action_label(*action, has_controls()) : "")));
  }
  clicks().SetCurSel(selected);
  OnSelectClick();
}

void MouseSetupDialog::OnSelectClick() {
  show_action(map_.find(MouseMap::clicks()[static_cast<std::size_t>(clicks().GetCurSel())]));
}

void MouseSetupDialog::OnAssign() {
  if (auto action = read_action()) {
    map_.set(MouseMap::clicks()[static_cast<std::size_t>(clicks().GetCurSel())], std::move(*action));
    show_values();
  }
}

void MouseSetupDialog::OnOK() {
  const bool light_pen = IsDlgButtonChecked(IDC_LIGHT_PEN) != 0;
  ActionFileDialog::OnOK();
  // The dialog stays open if the program did not write the file.
  if (m_nModalResult == IDOK) {
    profile_.pointer.light_pen = light_pen;
  }
}

// ---------------------------------------------------------------------------
// HotspotsDialog

BOOL HotspotsDialog::OnInitDialog() {
  CDialog::OnInitDialog();
  for (const auto& [id, value] : kHotspots) {
    CheckDlgButton(id, profile_.pointer.hotspots.*value);
  }
  return TRUE;
}

void HotspotsDialog::OnOK() {
  for (const auto& [id, value] : kHotspots) {
    profile_.pointer.hotspots.*value = IsDlgButtonChecked(id) != 0;
  }
  CDialog::OnOK();
}

}  // namespace openpcomm
