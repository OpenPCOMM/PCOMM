// SPDX-License-Identifier: AGPL-3.0-only
#include "keyboard_dialogs.h"

#include "language.h"

#include <afxdlgs.h>

#include <algorithm>
#include <utility>

#include "text.h"

namespace openpcomm {

namespace {

/// The types of actions, in the order of the list.
enum Kind { kFunction, kText, kMacro, kNothing };
constexpr const TCHAR* kKinds[] = {N_("Do a function"), N_("Type a text"), N_("Play a macro"), N_("Do nothing")};

constexpr const TCHAR* kFileFilter = N_("Keyboard files (*.kmp)|*.kmp|All files (*.*)|*.*||");

/// The other keys for each line of the list, as bits: Shift, Ctrl and Alt.
constexpr int kModifierBits[] = {0, 1, 2, 4, 3, 5, 6, 7};

}  // namespace

KeyboardType keyboard_of(SessionType type) {
  switch (type) {
    case SessionType::Display5250: return KeyboardType::Keyboard5250;
    case SessionType::DisplayVt: return KeyboardType::KeyboardVt;
    default: return KeyboardType::Keyboard3270;
  }
}

KeyboardMap load_keyboard(const Profile& profile, const CString& folder, CString& error) {
  const KeyboardType type = keyboard_of(profile.type);
  const CodePage* const page = type == KeyboardType::KeyboardVt ? nullptr : CodePage::find(profile.code_page);
  const bool bidi = page != nullptr && page->right_to_left();
  if (profile.keyboard.file.empty()) {
    return {type, profile.keyboard.layout, bidi};
  }
  const CString path = profile_file(profile.keyboard.file, folder);
  if (const auto text = read_file(path)) {
    return KeyboardMap::read(IniFile(*text), type, bidi);
  }
  error = tr("The program cannot read the keyboard file %1. The session uses the standard layout.", path);
  return {type, KeyboardLayout::Standard, bidi};
}

// ---------------------------------------------------------------------------
// ActionDialog

BEGIN_MESSAGE_MAP(ActionDialog, CDialog)
  ON_CBN_SELCHANGE(IDC_ACTION_KIND, OnKind)
END_MESSAGE_MAP()

BOOL ActionDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  auto& kinds = *static_cast<CComboBox*>(GetDlgItem(IDC_ACTION_KIND));
  for (const TCHAR* kind : kKinds) {
    kinds.AddString(tr(kind));
  }
  auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_ACTION_LIST));
  const auto all = named_actions();
  for (std::size_t i = 0; i < all.size(); ++i) {
    if ((all[i].keyboards & keyboards_) != 0) {
      list.SetItemData(list.AddString(translated(std::string(all[i].label))), static_cast<DWORD_PTR>(i));
    }
  }
  show_action(&first_);
  return TRUE;
}

/// Show the control that the type of action needs.
void ActionDialog::OnKind() {
  const int kind = static_cast<CComboBox*>(GetDlgItem(IDC_ACTION_KIND))->GetCurSel();
  GetDlgItem(IDC_ACTION_LIST)->ShowWindow(kind == kFunction ? SW_SHOW : SW_HIDE);
  GetDlgItem(IDC_ACTION_TEXT)->ShowWindow(kind == kText || kind == kMacro ? SW_SHOW : SW_HIDE);
  const TCHAR* help = _T("");
  if (kind == kText) {
    help = has_controls() ? tr("# and a letter is a control character, for example #M for Return and #[ for Escape. "
                            "Write ## for one #. Do not write a password here.")
                          : tr("Do not write a password here. The file is not secret.");
  } else if (kind == kMacro) {
    help = tr("Write the name of the macro file without its extension.");
  }
  SetDlgItemText(IDC_ACTION_HELP, help);
  GetDlgItem(IDC_ACTION_HELP)->ShowWindow(*help != 0 ? SW_SHOW : SW_HIDE);
}

void ActionDialog::show_action(const Action* action) {
  const Action value = action != nullptr ? *action : Action();
  int kind = kFunction;
  CString text;
  auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_ACTION_LIST));
  list.SetCurSel(-1);
  if (std::holds_alternative<std::monostate>(value)) {
    kind = kNothing;
  } else if (std::holds_alternative<TypeText>(value)) {
    kind = kText;
    const std::string quoted = action_text(value, has_controls());
    text = utf8_to_window(quoted.substr(1, quoted.size() - 2));
  } else if (const auto* macro = std::get_if<RunMacro>(&value)) {
    kind = kMacro;
    text = to_window(macro->name);
  } else {
    list.SetCurSel(list.FindStringExact(-1, translated(action_label(value))));
  }
  static_cast<CComboBox*>(GetDlgItem(IDC_ACTION_KIND))->SetCurSel(kind);
  SetDlgItemText(IDC_ACTION_TEXT, text);
  OnKind();
}

std::optional<Action> ActionDialog::read_action() {
  const int kind = static_cast<CComboBox*>(GetDlgItem(IDC_ACTION_KIND))->GetCurSel();
  if (kind == kNothing) {
    return Action();
  }
  if (kind == kFunction) {
    const auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_ACTION_LIST));
    if (const int index = list.GetCurSel(); index >= 0) {
      const auto& function = named_actions()[static_cast<std::size_t>(list.GetItemData(index))].function;
      return std::visit([](auto value) { return Action(value); }, function);
    }
    MessageBox(tr("Select a function in the list."), nullptr, MB_ICONEXCLAMATION);
    return std::nullopt;
  }
  CString text;
  GetDlgItemText(IDC_ACTION_TEXT, text);
  if (text.IsEmpty()) {
    MessageBox(kind == kText ? tr("Write the text to type.") : tr("Write the name of the macro."), nullptr,
               MB_ICONEXCLAMATION);
    return std::nullopt;
  }
  return kind == kText ? parse_action('"' + window_to_utf8(text) + '"', has_controls()) : Action(RunMacro{from_window(text)});
}

// ---------------------------------------------------------------------------
// CustomizeKeyboardDialog

BEGIN_MESSAGE_MAP(CustomizeKeyboardDialog, ActionDialog)
  ON_BN_CLICKED(IDC_KEYBOARD_PICTURE, OnSelectKey)
  ON_LBN_SELCHANGE(IDC_CHORDS, OnSelectChord)
  ON_BN_CLICKED(IDC_NUM_LOCK, OnNumLock)
  ON_BN_CLICKED(IDC_ASSIGN, OnAssign)
  ON_BN_CLICKED(IDC_RESET_KEY, OnResetKey)
  ON_BN_CLICKED(IDC_RESET_ALL, OnResetAll)
END_MESSAGE_MAP()

CustomizeKeyboardDialog::CustomizeKeyboardDialog(KeyboardMap& map, CWnd* parent)
    : ActionDialog(IDD_CUSTOMIZE_KEYBOARD,
                   map.type() == KeyboardType::KeyboardVt             ? kOnVt
                   : map.layout() == KeyboardLayout::Combined         ? kOnFields
                   : map.type() == KeyboardType::Keyboard5250         ? kOn5250
                                                                      : kOn3270,
                   parent),
      result_(map), map_(map) {}

BOOL CustomizeKeyboardDialog::OnInitDialog() {
  ActionDialog::OnInitDialog();
  const auto changed = [this](std::uint8_t position) {
    return std::ranges::any_of(map_.changes(), [position](const auto& item) { return item.first.position == position; });
  };
  if (!picture_.replace(*this, IDC_KEYBOARD_PICTURE, changed)) {
    EndDialog(IDCANCEL);
    return TRUE;
  }
  int tab = 60;  // In units of the dialog.
  chords().SetTabStops(1, &tab);
  OnSelectKey();
  return TRUE;
}

/// Return the key for a line of the list.
KeyChord CustomizeKeyboardDialog::chord(int index) const {
  const int bits = kModifierBits[index];
  return {picture_.selected(), (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
}

/// Show the functions of the selected key, and keep the selected line.
void CustomizeKeyboardDialog::show_key() {
  const int selected = std::max(chords().GetCurSel(), 0);
  SetDlgItemText(IDC_KEY_TEXT, tr("Functions of the key %1:", to_window(key_name(picture_.selected()))));
  chords().ResetContent();
  for (int i = 0; i < static_cast<int>(std::size(kModifierBits)); ++i) {
    const KeyChord item = chord(i);
    const Action* action = map_.find(item);
    KeyChord only_modifiers = item;
    only_modifiers.position = 0;
    const std::string modifiers = chord_name(only_modifiers);
    CString line =
        modifiers.empty() ? tr("Alone") : tr("With %1", to_window(modifiers.substr(0, modifiers.size() - 1)));
    line += _T("\t") + (action != nullptr ? translated(action_label(*action, map_.has_controls())) : CString());
    if (map_.is_changed(item)) {
      line += _T("  ") + tr("(changed)");
    }
    chords().AddString(line);
  }
  chords().SetCurSel(selected);
  picture_.Invalidate();
  OnSelectChord();
}

void CustomizeKeyboardDialog::OnSelectKey() {
  chords().SetCurSel(0);
  show_key();
}

void CustomizeKeyboardDialog::OnSelectChord() {
  const KeyChord item = chord(std::max(chords().GetCurSel(), 0));
  show_action(map_.find(item));
  GetDlgItem(IDC_RESET_KEY)->EnableWindow(map_.is_changed(item));
  GetDlgItem(IDC_RESET_ALL)->EnableWindow(!map_.changes().empty());
}

void CustomizeKeyboardDialog::OnNumLock() {
  picture_.set_num_lock(IsDlgButtonChecked(IDC_NUM_LOCK) != 0);
  show_key();
}

void CustomizeKeyboardDialog::OnAssign() {
  if (auto action = read_action()) {
    map_.set(chord(chords().GetCurSel()), std::move(*action));
    show_key();
  }
}

void CustomizeKeyboardDialog::OnResetKey() {
  map_.reset(chord(chords().GetCurSel()));
  show_key();
}

void CustomizeKeyboardDialog::OnResetAll() {
  if (MessageBox(tr("All keys get the function of the layout. Do you want to continue?"), tr("Customize Keyboard"),
                 MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
    map_ = KeyboardMap(map_.type(), map_.layout());
    show_key();
  }
}

void CustomizeKeyboardDialog::OnOK() {
  result_ = map_;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// KeyboardDialog

BEGIN_MESSAGE_MAP(KeyboardDialog, CDialog)
  ON_COMMAND_RANGE(IDC_LAYOUT_STANDARD, IDC_LAYOUT_FILE, OnLayout)
  ON_BN_CLICKED(IDC_KEYBOARD_BROWSE, OnBrowse)
  ON_BN_CLICKED(IDC_CUSTOMIZE, OnCustomize)
END_MESSAGE_MAP()

KeyboardDialog::KeyboardDialog(Profile& profile, CString folder, CWnd* parent)
    : ProfileDialog(IDD_KEYBOARD, profile, parent), folder_(std::move(folder)) {}

BOOL KeyboardDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const KeyboardSettings& now = profile_.keyboard;
  CheckRadioButton(IDC_LAYOUT_STANDARD, IDC_LAYOUT_FILE,
                   now.file.empty() ? IDC_LAYOUT_STANDARD + static_cast<int>(now.layout) : IDC_LAYOUT_FILE);
  SetDlgItemText(IDC_KEYBOARD_FILE, to_window(now.file));
  if (profile_.type == SessionType::DisplayVt) {
    // A VT display has only one layout.
    GetDlgItem(IDC_LAYOUT_CLASSIC)->EnableWindow(FALSE);
    GetDlgItem(IDC_LAYOUT_COMBINED)->EnableWindow(FALSE);
  }
  OnLayout(0);
  return TRUE;
}

void KeyboardDialog::OnLayout(UINT) {
  GetDlgItem(IDC_KEYBOARD_FILE)->EnableWindow(IsDlgButtonChecked(IDC_LAYOUT_FILE) != 0);
}

void KeyboardDialog::OnBrowse() {
  CFileDialog dialog(TRUE, _T("kmp"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST, tr(kFileFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    CheckRadioButton(IDC_LAYOUT_STANDARD, IDC_LAYOUT_FILE, IDC_LAYOUT_FILE);
    SetDlgItemText(IDC_KEYBOARD_FILE, dialog.GetPathName());
    OnLayout(0);
  }
}

/// Return the settings of the controls.
KeyboardSettings KeyboardDialog::settings() {
  const int selected = GetCheckedRadioButton(IDC_LAYOUT_STANDARD, IDC_LAYOUT_FILE);
  if (selected == IDC_LAYOUT_FILE) {
    return {KeyboardLayout::Standard, from_window(trimmed_text(IDC_KEYBOARD_FILE))};
  }
  return {static_cast<KeyboardLayout>(selected - IDC_LAYOUT_STANDARD), ""};
}

/// Change the keys, then save them in a file.
void KeyboardDialog::OnCustomize() {
  Profile changed = profile_;
  changed.keyboard = settings();
  CString error;
  const KeyboardMap old = load_keyboard(changed, folder_, error);
  if (!error.IsEmpty()) {
    MessageBox(error, tr("Keyboard Setup"), MB_ICONEXCLAMATION);
    return;
  }
  KeyboardMap map = old;
  if (CustomizeKeyboardDialog(map, this).DoModal() != IDOK || map == old) {
    return;
  }
  const CString current = to_window(changed.keyboard.file);
  CFileDialog dialog(FALSE, _T("kmp"), current.IsEmpty() ? nullptr : static_cast<LPCTSTR>(current),
                     OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, tr(kFileFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() != IDOK) {
    return;
  }
  const CString path = dialog.GetPathName();
  // The lines that the program does not know must stay in the file.
  const auto text = current.IsEmpty() ? std::nullopt : read_file(profile_file(changed.keyboard.file, folder_));
  if (!write_file(path, map.to_file(text ? IniFile(*text) : IniFile()).text())) {
    MessageBox(tr("The program cannot write the file %1.", path), tr("Keyboard Setup"), MB_ICONEXCLAMATION);
    return;
  }
  CheckRadioButton(IDC_LAYOUT_STANDARD, IDC_LAYOUT_FILE, IDC_LAYOUT_FILE);
  SetDlgItemText(IDC_KEYBOARD_FILE, path);
  OnLayout(0);
}

void KeyboardDialog::OnOK() {
  Profile changed = profile_;
  changed.keyboard = settings();
  CString error;
  load_keyboard(changed, folder_, error);
  if (IsDlgButtonChecked(IDC_LAYOUT_FILE) != 0 && changed.keyboard.file.empty()) {
    error = tr("Select a keyboard file.");
  }
  if (!error.IsEmpty()) {
    MessageBox(error, tr("Keyboard Setup"), MB_ICONEXCLAMATION);
    return;
  }
  profile_.keyboard = changed.keyboard;
  CDialog::OnOK();
}

}  // namespace openpcomm
