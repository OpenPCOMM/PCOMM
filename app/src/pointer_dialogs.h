// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the keypad, the mouse and the hotspots.
#pragma once

#include <afxwin.h>

#include <optional>
#include <string>

#include "button_grid.h"
#include "keyboard_dialogs.h"
#include "openpcomm/mouse_map.h"

namespace openpcomm {

/// The base class of the dialogs that change a file with actions. The
/// template has the controls IDC_SETUP_FILE, IDC_SETUP_OPEN, IDC_SETUP_SAVE
/// and IDC_SETUP_STANDARD.
class ActionFileDialog : public ActionDialog {
 protected:
  /// @param id         The number of the template.
  /// @param profile    The settings of the session.
  /// @param file       The path of the file in the settings. OK changes it.
  /// @param extension  The extension of the files.
  /// @param folder     The folder for a file without a path.
  /// @param parent     The owner window.
  ActionFileDialog(UINT id, Profile& profile, std::string& file, CString extension, CString folder, CWnd* parent);

  /// Show the values. A derived class calls this function last.
  BOOL OnInitDialog() override;
  void OnOK() override;
  /// Return the content for the file.
  virtual IniFile content() const = 0;
  /// Use the content of a file, or the standard values.
  /// @param file  The file, or nullptr.
  /// @return False if a different program made the file.
  virtual bool use(const IniFile* file) = 0;
  /// Show the values after use().
  virtual void show_values() = 0;
  /// Return the type of keyboard of the session.
  KeyboardType keyboard() const { return keyboard_of(profile_.type); }

  afx_msg void OnOpen();
  afx_msg void OnSaveAs() { save(true); }
  afx_msg void OnStandard();
  DECLARE_MESSAGE_MAP()

  Profile& profile_;

 private:
  bool load(const CString& path);
  bool save(bool ask);
  void show_file();
  void show_error(const CString& text);

  std::string& file_;
  CString extension_;
  CString folder_;
  CString path_;      ///< The file now, or an empty text for the standard values.
  std::string last_;  ///< The content of the file, to find changes.
};

/// Changes the buttons of the keypad.
class KeypadSetupDialog : public ActionFileDialog {
 public:
  KeypadSetupDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  IniFile content() const override { return keypad_.to_file(keyboard()); }
  bool use(const IniFile* file) override;
  void show_values() override;
  afx_msg void OnPad();
  afx_msg void OnSize();
  afx_msg void OnAssign();
  afx_msg void OnColor();
  afx_msg void OnUsualColor();
  DECLARE_MESSAGE_MAP()

 private:
  CComboBox& combo(int id) { return *static_cast<CComboBox*>(GetDlgItem(id)); }
  ActionButton& button() { return keypad_.pads[pad_][static_cast<std::size_t>(grid_.selected())]; }
  void show_button();

  Keypad keypad_;
  int pad_ = 0;
  ButtonGrid grid_{true};
};

/// Changes the functions of the mouse buttons.
class MouseSetupDialog : public ActionFileDialog {
 public:
  MouseSetupDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  IniFile content() const override { return map_.to_file(keyboard()); }
  bool use(const IniFile* file) override;
  void show_values() override;
  afx_msg void OnSelectClick();
  afx_msg void OnAssign();
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& clicks() { return *static_cast<CListBox*>(GetDlgItem(IDC_CLICKS)); }

  MouseMap map_;
};

/// Selects the words that are hotspots.
class HotspotsDialog : public ProfileDialog {
 public:
  HotspotsDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_HOTSPOTS, profile, parent) {}

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

}  // namespace openpcomm
