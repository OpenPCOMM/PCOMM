// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs that change a profile, the trace dialog and the About dialog.
#pragma once

#include <afxwin.h>

#include "dialog.h"
#include "openpcomm/profile.h"
#include "openpcomm/trace.h"

namespace openpcomm {

/// The base class of each dialog that changes a profile. The OK button
/// writes the values of the controls to the profile.
class ProfileDialog : public Dialog {
 public:
  /// @param id       The number of the dialog template.
  /// @param profile  The profile to show and to change.
  /// @param parent   The owner window.
  ProfileDialog(UINT id, Profile& profile, CWnd* parent) : Dialog(id, parent), profile_(profile) {}

 protected:
  /// Add a text to a combo box.
  /// @param id    The number of the combo box.
  /// @param text  The text.
  /// @param data  A number to find the item again.
  void add_item(int id, const CString& text, int data = 0);
  /// Return the number of the selected item of a combo box.
  int selected_data(int id);
  /// Select the item with a number in a combo box.
  void select_data(int id, int data);
  /// Return the text of a control without the spaces at its ends.
  CString trimmed_text(int id);
  /// Fill the combo box of the screen size and show the one of the profile.
  /// @param sizes  The sizes in the list.
  void show_sizes(const std::vector<ScreenSize>& sizes);
  /// Write the size in the combo box to the profile.
  /// @return False if the size is not correct. Then the user sees a message.
  bool read_size();
  /// Fill the combo box IDC_FACE with the fonts that have a fixed width.
  /// @param current  The name of the font to select.
  void show_fonts(const std::string& current);
  /// Show the printer session of a display and the list of the profiles for
  /// printers.
  void show_printer_session();
  /// Write the printer session to the profile.
  void read_printer_session();
  /// Fill the combo box of the code pages and select the one of the profile.
  void show_code_pages();

  Profile& profile_;
};

/// Selects the host type, and opens the dialogs for the link and the session.
class SessionDialog : public ProfileDialog {
 public:
  SessionDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnLink();
  afx_msg void OnParameters();
  afx_msg void OnHostType();
  afx_msg void OnLinkType();
  DECLARE_MESSAGE_MAP()

 private:
  void show_summary();
  Profile& result_;
  Profile copy_;  ///< Cancel must also cancel the other two dialogs.
};

/// The parameters of the TCP connection.
class LinkDialog : public ProfileDialog {
 public:
  LinkDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnSecurity();
  afx_msg void OnCertificates();
  DECLARE_MESSAGE_MAP()

 private:
  TlsSettings tls_;  ///< The certificates. Cancel must not keep them.
};

/// The parameters of the 3270 display.
class ParametersDialog : public ProfileDialog {
 public:
  ParametersDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The parameters of the 5250 display.
class Parameters5250Dialog : public ProfileDialog {
 public:
  Parameters5250Dialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The parameters of the VT display.
class ParametersVtDialog : public ProfileDialog {
 public:
  ParametersVtDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The part that is the same for the parameters of all printer sessions.
class PrinterDialog : public ProfileDialog {
 protected:
  using ProfileDialog::ProfileDialog;
  BOOL OnInitDialog() override;
  /// Write the values to the profile and close the dialog, if they are correct.
  void OnOK() override;
};

/// The parameters of a 3270 printer session.
class Printer3270Dialog : public PrinterDialog {
 public:
  Printer3270Dialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The parameters of a 5250 printer session.
class Printer5250Dialog : public PrinterDialog {
 public:
  Printer5250Dialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnTransform();
  DECLARE_MESSAGE_MAP()
};

/// Asks for a password. The program does not save it.
class PasswordDialog : public Dialog {
 public:
  /// Ask for the password of the automatic sign-on.
  /// @param profile  The settings with the host and the user.
  /// @param parent   The owner window.
  PasswordDialog(const Profile& profile, CWnd* parent);
  /// Ask for a different password.
  /// @param title   The title of the window.
  /// @param text    A text about the password.
  /// @param cancel  The text of the button to continue without a password.
  /// @param parent  The owner window.
  PasswordDialog(CString title, CString text, CString cancel, CWnd* parent);

  /// Return the password in ISO 8859-1.
  const std::string& password() const { return password_; }
  /// Return the text that the user typed.
  const CString& text() const { return typed_; }
  /// Show the characters, for a text that is not a password.
  void set_visible(bool visible) { visible_ = visible; }
  /// Set the text that the user can change.
  void set_text(const CString& text) { typed_ = text; }

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;

 private:
  CString title_;
  CString text_;
  CString cancel_;
  CString typed_;
  std::string password_;
  bool visible_ = false;
};

/// The font.
class FontDialog : public ProfileDialog {
 public:
  FontDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnMode();
  DECLARE_MESSAGE_MAP()
};

/// The color map.
class ColorsDialog : public ProfileDialog {
 public:
  ColorsDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnChangeColor();
  afx_msg void OnDefaults();
  afx_msg void OnHighContrast();
  afx_msg void OnDrawItem(int id, LPDRAWITEMSTRUCT item);
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& list() { return *static_cast<CListBox*>(GetDlgItem(list_id_)); }
  int list_id_;
  Appearance::Colors colors_;
};

/// The cursor and the rule lines.
class CursorDialog : public ProfileDialog {
 public:
  CursorDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// The options of cut, copy and paste.
class EditOptionsDialog : public ProfileDialog {
 public:
  EditOptionsDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnChange();
  DECLARE_MESSAGE_MAP()
};

/// The base class of each dialog that shows text in columns.
class TextDialog : public Dialog {
 protected:
  using Dialog::Dialog;
  /// Give a control a font with a fixed width, and permit long text.
  /// @param id  The number of the edit control.
  /// @return The control.
  CEdit& prepare_text(int id);

 private:
  CFont font_;
};

/// Shows the trace of a session while it grows.
class TraceDialog : public TextDialog {
 public:
  /// @param trace     The trace to show.
  /// @param codepage  The code page for the characters.
  /// @param parent    The owner window.
  TraceDialog(Trace& trace, const CodePage* codepage, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  afx_msg void OnTimer(UINT_PTR id);
  afx_msg void OnRecord();
  afx_msg void OnSave();
  DECLARE_MESSAGE_MAP()

 private:
  std::string format(std::size_t first) const;
  void show_new();
  Trace& trace_;
  const CodePage* codepage_;
  std::size_t shown_ = 0;
};

/// Shows the text of the clipboard.
class ClipboardDialog : public TextDialog {
 public:
  explicit ClipboardDialog(CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
};


/// Selects the language of the program.
class LanguageDialog : public Dialog {
 public:
  explicit LanguageDialog(CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;

 private:
  std::vector<std::string> codes_;  ///< The code of each language in the list.
};

/// The version and the license.
class AboutDialog : public Dialog {
 public:
  explicit AboutDialog(CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
};

/// Return the name of a host code page for the user.
CString code_page_name(int number);

}  // namespace openpcomm
