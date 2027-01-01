// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for macros.
#pragma once

#include <afxwin.h>

#include "dialog.h"
#include "keyboard_dialogs.h"
#include "macros.h"

namespace openpcomm {

/// Asks for the name of a new macro.
class RecordMacroDialog : public Dialog {
 public:
  /// @param folder       The folder for the file.
  /// @param has_express  True if the session can use express logon.
  /// @param application  The application for express logon in the settings.
  /// @param parent       The owner window.
  RecordMacroDialog(MacroFolder folder, bool has_express, CString application, CWnd* parent);

  /// Return the name of the macro.
  const CString& name() const { return name_; }
  /// Return the text about the macro.
  const CString& description() const { return description_; }
  /// Return the application for express logon, or an empty text.
  const CString& express_application() const { return application_; }

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnExpress();
  DECLARE_MESSAGE_MAP()

 private:
  MacroFolder folder_;
  bool has_express_;
  CString name_;
  CString description_;
  CString application_;
};

/// The base class of the dialogs with a list of macros.
class MacroListDialog : public ProfileDialog {
 protected:
  /// @param id       The number of the template. It has the list IDC_MACROS.
  /// @param profile  The settings.
  /// @param folder   The folder with the files.
  /// @param parent   The owner window.
  MacroListDialog(UINT id, Profile& profile, MacroFolder folder, CWnd* parent)
      : ProfileDialog(id, profile, parent), folder_(std::move(folder)) {}

  BOOL OnInitDialog() override;
  /// Fill the list, and select a macro.
  void show_names(const CString& selected);
  /// Return the name of the selected macro, or an empty text.
  CString selected();
  /// Show the description and set the buttons for the selected macro.
  virtual void show_selected();
  afx_msg void OnSelect() { show_selected(); }
  DECLARE_MESSAGE_MAP()

  MacroFolder folder_;
};

/// Selects a macro to play.
class PlayMacroDialog : public MacroListDialog {
 public:
  PlayMacroDialog(MacroFolder folder, CWnd* parent);
  /// Return the name of the macro.
  const CString& name() const { return name_; }

 protected:
  void OnOK() override;
  afx_msg void OnOpen() { OnOK(); }
  DECLARE_MESSAGE_MAP()

 private:
  Profile no_profile_;
  CString name_;
};

/// Makes, changes and deletes macros, and selects the one that starts with
/// the session.
class MacroSetupDialog : public MacroListDialog {
 public:
  MacroSetupDialog(Profile& profile, MacroFolder folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  void show_selected() override;
  afx_msg void OnNew();
  afx_msg void OnEdit();
  afx_msg void OnDelete();
  DECLARE_MESSAGE_MAP()

 private:
  void edit(const CString& name, const std::string& content);
  void show_start_macro(const CString& name);
};

/// Changes the text of a macro.
class EditMacroDialog : public ActionDialog {
 public:
  /// @param path     The file. It can be new.
  /// @param content  The text to change.
  /// @param type     The type of keyboard of the session.
  /// @param parent   The owner window.
  EditMacroDialog(CString path, std::string content, KeyboardType type, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnInsert();
  DECLARE_MESSAGE_MAP()

 private:
  CEdit& text() { return *static_cast<CEdit*>(GetDlgItem(IDC_MACRO_TEXT)); }
  CString content();
  CString path_;
  std::string content_;
  CFont font_;
};

/// Does one function, one text or one macro.
class ActionNowDialog : public ActionDialog {
 public:
  /// @param type    The type of keyboard of the session.
  /// @param parent  The owner window.
  ActionNowDialog(KeyboardType type, CWnd* parent);
  /// Return the action that the user selected.
  const Action& action() const { return action_; }

 protected:
  void OnOK() override;

 private:
  Action action_;
};

}  // namespace openpcomm
