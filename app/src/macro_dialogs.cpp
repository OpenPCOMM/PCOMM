// SPDX-License-Identifier: AGPL-3.0-only
#include "macro_dialogs.h"

#include "language.h"

#include <utility>

#include "text.h"

namespace openpcomm {

namespace {

constexpr const TCHAR* kTitle = N_("Macro Setup");

/// The start of a new file.
struct NewMacro {
  const TCHAR* name;
  const char* text;
};

constexpr NewMacro kNewMacros[] = {
    {N_("Macro"), "Description =\r\n[wait app]\r\n"},
    {N_("Script in Lua"), "[PCOMM SCRIPT HEADER]\r\nLANGUAGE=LUA\r\nDESCRIPTION=\r\n[PCOMM SCRIPT SOURCE]\r\n"
                          "autECLSession.SetConnectionByName(ThisSessionName)\r\n"
                          "autECLSession.autECLOIA.WaitForAppAvailable()\r\n"},
    {N_("Script in VBScript"), "[PCOMM SCRIPT HEADER]\r\nLANGUAGE=VBSCRIPT\r\nDESCRIPTION=\r\n[PCOMM SCRIPT SOURCE]\r\n"
                               "Option Explicit\r\nautECLSession.SetConnectionByName(ThisSessionName)\r\n"
                               "autECLSession.autECLOIA.WaitForAppAvailable\r\n"},
};

/// Ask for the name and the type of a new file.
class NameDialog : public Dialog {
 public:
  explicit NameDialog(CWnd* parent) : Dialog(IDD_MACRO_NAME, parent) {}
  /// Return the name without spaces at its ends.
  const CString& name() const { return name_; }
  /// Return the start of the file.
  const char* start() const { return kNewMacros[type_].text; }

 protected:
  BOOL OnInitDialog() override {
    Dialog::OnInitDialog();
    for (const NewMacro& item : kNewMacros) {
      types().AddString(tr(item.name));
    }
    types().SetCurSel(0);
    return TRUE;
  }
  void OnOK() override {
    type_ = types().GetCurSel();
    GetDlgItemText(IDC_MACRO_NAME, name_);
    name_.TrimLeft();
    name_.TrimRight();
    CDialog::OnOK();
  }

 private:
  CComboBox& types() { return *static_cast<CComboBox*>(GetDlgItem(IDC_MACRO_LANGUAGE)); }
  int type_ = 0;
  CString name_;
};

/// Return true if a macro can have a name. Else tell the user.
/// @param name    The name.
/// @param folder  The folder for the file.
/// @param parent  The owner of the message box.
bool is_good_name(const CString& name, const MacroFolder& folder, CWnd& parent) {
  if (name.IsEmpty() || name.FindOneOf(_T("\\/:*?\"<>|")) >= 0) {
    parent.MessageBox(tr("Write a name for the macro. It is the name of a file, thus it cannot have the characters "
                      "\\ / : * ? \" < > |"), tr(kTitle), MB_ICONEXCLAMATION);
    return false;
  }
  return !read_file(folder.path_of(name)) ||
         parent.MessageBox(tr("A macro with the name %1 is there. Do you want to replace it?", name), tr(kTitle),
                           MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

/// Return the functions of a keyboard, from KeyboardSet.
int set_of(KeyboardType type) {
  return type == KeyboardType::KeyboardVt ? kOnVt : type == KeyboardType::Keyboard5250 ? kOn5250 : kOn3270;
}

}  // namespace

// ---------------------------------------------------------------------------
// RecordMacroDialog

BEGIN_MESSAGE_MAP(RecordMacroDialog, CDialog)
  ON_BN_CLICKED(IDC_MACRO_EXPRESS, OnExpress)
END_MESSAGE_MAP()

RecordMacroDialog::RecordMacroDialog(MacroFolder folder, bool has_express, CString application, CWnd* parent)
    : Dialog(IDD_RECORD_MACRO, parent), folder_(std::move(folder)), has_express_(has_express),
      application_(std::move(application)) {}

BOOL RecordMacroDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetDlgItemText(IDC_MACRO_APPLICATION, application_);
  GetDlgItem(IDC_MACRO_EXPRESS)->EnableWindow(has_express_);
  OnExpress();
  return TRUE;
}

void RecordMacroDialog::OnExpress() {
  GetDlgItem(IDC_MACRO_APPLICATION)->EnableWindow(IsDlgButtonChecked(IDC_MACRO_EXPRESS) != 0);
}

void RecordMacroDialog::OnOK() {
  const auto trimmed = [this](int id) {
    CString text;
    GetDlgItemText(id, text);
    text.TrimLeft();
    text.TrimRight();
    return text;
  };
  name_ = trimmed(IDC_MACRO_NAME);
  description_ = trimmed(IDC_MACRO_DESCRIPTION);
  const bool express = IsDlgButtonChecked(IDC_MACRO_EXPRESS) != 0;
  application_ = express ? trimmed(IDC_MACRO_APPLICATION) : CString();
  if (express && application_.IsEmpty()) {
    MessageBox(tr("Write the name of the host application."), tr(kTitle), MB_ICONEXCLAMATION);
  } else if (is_good_name(name_, folder_, *this)) {
    CDialog::OnOK();
  }
}

// ---------------------------------------------------------------------------
// MacroListDialog

BEGIN_MESSAGE_MAP(MacroListDialog, ProfileDialog)
  ON_LBN_SELCHANGE(IDC_MACROS, OnSelect)
END_MESSAGE_MAP()

BOOL MacroListDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetDlgItemText(IDC_MACRO_FOLDER, folder_.path());
  show_names(to_window(profile_.start_macro));
  return TRUE;
}

void MacroListDialog::show_names(const CString& selected) {
  auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_MACROS));
  list.ResetContent();
  for (const CString& name : folder_.names()) {
    list.AddString(name);
  }
  if (selected.IsEmpty() || list.SelectString(-1, selected) == LB_ERR) {
    list.SetCurSel(0);
  }
  show_selected();
}

CString MacroListDialog::selected() {
  const auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_MACROS));
  CString out;
  if (const int index = list.GetCurSel(); index >= 0) {
    list.GetText(index, out);
  }
  return out;
}

void MacroListDialog::show_selected() {
  const CString name = selected();
  CString text = name.IsEmpty() ? tr("There are no macros in this folder.") : _T("");
  if (const auto content = name.IsEmpty() ? std::nullopt : read_file(folder_.path_of(name))) {
    text = is_script(*content) ? tr("Script. %1", utf8_to_window(Script::read(*content).description))
                               : utf8_to_window(Macro::read(*content, keyboard_of(profile_.type) == KeyboardType::KeyboardVt).description());
  }
  SetDlgItemText(IDC_MACRO_DESCRIPTION, text);
}

// ---------------------------------------------------------------------------
// PlayMacroDialog

BEGIN_MESSAGE_MAP(PlayMacroDialog, MacroListDialog)
  ON_LBN_DBLCLK(IDC_MACROS, OnOpen)
END_MESSAGE_MAP()

PlayMacroDialog::PlayMacroDialog(MacroFolder folder, CWnd* parent)
    : MacroListDialog(IDD_PLAY_MACRO, no_profile_, std::move(folder), parent) {}

void PlayMacroDialog::OnOK() {
  name_ = selected();
  if (!name_.IsEmpty()) {
    CDialog::OnOK();
  }
}

// ---------------------------------------------------------------------------
// MacroSetupDialog

BEGIN_MESSAGE_MAP(MacroSetupDialog, MacroListDialog)
  ON_BN_CLICKED(IDC_MACRO_NEW, OnNew)
  ON_BN_CLICKED(IDC_MACRO_EDIT, OnEdit)
  ON_BN_CLICKED(IDC_MACRO_DELETE, OnDelete)
  ON_LBN_DBLCLK(IDC_MACROS, OnEdit)
END_MESSAGE_MAP()

MacroSetupDialog::MacroSetupDialog(Profile& profile, MacroFolder folder, CWnd* parent)
    : MacroListDialog(IDD_MACRO_SETUP, profile, std::move(folder), parent) {}

BOOL MacroSetupDialog::OnInitDialog() {
  MacroListDialog::OnInitDialog();
  show_start_macro(to_window(profile_.start_macro));
  return TRUE;
}

/// Fill the list of the macros that can start with the session.
void MacroSetupDialog::show_start_macro(const CString& name) {
  auto& list = *static_cast<CComboBox*>(GetDlgItem(IDC_START_MACRO));
  list.ResetContent();
  list.AddString(tr("(none)"));
  for (const CString& item : folder_.names()) {
    list.AddString(item);
  }
  const int found = name.IsEmpty() ? 0 : list.FindStringExact(0, name);
  // The settings can have a macro from a different folder.
  list.SetCurSel(found != CB_ERR ? found : list.AddString(name));
}

void MacroSetupDialog::show_selected() {
  MacroListDialog::show_selected();
  const bool any = !selected().IsEmpty();
  GetDlgItem(IDC_MACRO_EDIT)->EnableWindow(any);
  GetDlgItem(IDC_MACRO_DELETE)->EnableWindow(any);
}

/// Change a macro, then show the list again.
/// @param name     The name.
/// @param content  The text of the file.
void MacroSetupDialog::edit(const CString& name, const std::string& content) {
  if (EditMacroDialog(folder_.path_of(name), content, keyboard_of(profile_.type), this).DoModal() == IDOK) {
    const CString start = trimmed_text(IDC_START_MACRO);
    show_names(name);
    show_start_macro(start == tr("(none)") ? CString() : start);
  }
}

void MacroSetupDialog::OnNew() {
  NameDialog dialog(this);
  if (dialog.DoModal() == IDOK && is_good_name(dialog.name(), folder_, *this)) {
    edit(dialog.name(), dialog.start());
  }
}

void MacroSetupDialog::OnEdit() {
  const CString name = selected();
  const auto content = name.IsEmpty() ? std::nullopt : read_file(folder_.path_of(name));
  if (content) {
    edit(name, *content);
  }
}

void MacroSetupDialog::OnDelete() {
  const CString name = selected();
  if (MessageBox(tr("Do you want to delete the macro %1? You cannot undo this.", name), tr(kTitle),
                 MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
    if (!DeleteFile(folder_.path_of(name))) {
      MessageBox(tr("The program cannot delete the file."), tr(kTitle), MB_ICONEXCLAMATION);
    }
    show_names(_T(""));
  }
}

void MacroSetupDialog::OnOK() {
  const auto& list = *static_cast<CComboBox*>(GetDlgItem(IDC_START_MACRO));
  profile_.start_macro = list.GetCurSel() > 0 ? from_window(trimmed_text(IDC_START_MACRO)) : std::string();
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// EditMacroDialog

BEGIN_MESSAGE_MAP(EditMacroDialog, ActionDialog)
  ON_BN_CLICKED(IDC_MACRO_INSERT, OnInsert)
  ON_LBN_DBLCLK(IDC_ACTION_LIST, OnInsert)
END_MESSAGE_MAP()

EditMacroDialog::EditMacroDialog(CString path, std::string content, KeyboardType type, CWnd* parent)
    : ActionDialog(IDD_EDIT_MACRO, set_of(type), parent, Key::Enter), path_(std::move(path)), content_(std::move(content)) {}

BOOL EditMacroDialog::OnInitDialog() {
  ActionDialog::OnInitDialog();
  SetWindowText(tr("Edit Macro - %1", file_title(path_)));
  font_.CreatePointFont(90, _T("Courier New"));
  text().SetFont(&font_);
  // The control needs the line ends of Windows.
  CString content = utf8_to_window(Macro::text_of(content_));
  content.Replace(_T("\r\n"), _T("\n"));
  content.Replace(_T("\n"), _T("\r\n"));
  text().SetWindowText(content);
  const int end = text().GetWindowTextLength();
  text().SetSel(end, end);
  text().SetFocus();
  return FALSE;
}

/// Add the selected function in a new line after the cursor.
void EditMacroDialog::OnInsert() {
  const auto action = read_action();
  if (!action) {
    return;
  }
  int start = 0, end = 0;
  text().GetSel(start, end);
  const std::string bytes = window_to_utf8(content());
  const CString line = utf8_to_window(is_script(bytes) ? Script::read(bytes).line_of(*action)
                                                       : action_text(*action, has_controls()));
  const bool line_start = text().LineIndex(text().LineFromChar(start)) == start;
  text().ReplaceSel((line_start ? _T("") : _T("\r\n")) + line + (line_start ? _T("\r\n") : _T("")), TRUE);
  text().SetFocus();
}

/// Return the text of the control.
CString EditMacroDialog::content() {
  CString out;
  text().GetWindowText(out);
  return out;
}

void EditMacroDialog::OnOK() {
  const std::string bytes = window_to_utf8(content());
  // A script tells its errors when it plays.
  if (const std::string error = is_script(bytes) ? std::string() : Macro::read(bytes, has_controls()).error(); !error.empty()) {
    MessageBox(translated(error), tr(kTitle), MB_ICONEXCLAMATION);
  } else if (!write_file(path_, bytes)) {
    MessageBox(tr("The program cannot write the file %1.", path_), tr(kTitle), MB_ICONEXCLAMATION);
  } else {
    CDialog::OnOK();
  }
}

// ---------------------------------------------------------------------------
// ActionNowDialog

ActionNowDialog::ActionNowDialog(KeyboardType type, CWnd* parent) : ActionDialog(IDD_ACTION_NOW, set_of(type), parent, Key::Enter) {}

void ActionNowDialog::OnOK() {
  if (const auto action = read_action()) {
    action_ = *action;
    CDialog::OnOK();
  }
}

}  // namespace openpcomm
