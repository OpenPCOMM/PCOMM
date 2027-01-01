// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs that give functions to the keys.
#pragma once

#include <afxwin.h>

#include "../res/resource.h"
#include "dialogs.h"
#include "keyboard_picture.h"
#include "openpcomm/keyboard_map.h"

namespace openpcomm {

/// Return the type of keyboard for a type of session.
KeyboardType keyboard_of(SessionType type);
/// Return the keys of a session. If the program cannot read the file, the
/// keys are the ones of the standard layout.
/// @param profile  The settings of the session.
/// @param folder   The folder for a file without a path.
/// @param error    Gets a text for the user if there is an error.
KeyboardMap load_keyboard(const Profile& profile, const CString& folder, CString& error);

/// Lets the user select one of the functions, a text or a macro. Dialogs
/// for keys, the keypad and the mouse inherit from it.
class ActionDialog : public CDialog {
 public:
  /// @param id         The number of the dialog template. It has the controls
  ///                   IDC_ACTION_KIND, IDC_ACTION_LIST, IDC_ACTION_TEXT and
  ///                   IDC_ACTION_HELP.
  /// @param keyboards  The keyboards of the functions to show, from
  ///                   KeyboardSet.
  /// @param parent     The owner window.
  /// @param first      The action that shows first.
  ActionDialog(UINT id, int keyboards, CWnd* parent, Action first = {})
      : CDialog(id, parent), keyboards_(keyboards), first_(std::move(first)) {}

 protected:
  BOOL OnInitDialog() override;
  /// Show an action in the controls.
  void show_action(const Action* action);
  /// Return the action of the controls.
  /// @return No value if it is not complete. Then the user sees a message.
  std::optional<Action> read_action();
  /// Return true if a text can have control characters.
  bool has_controls() const { return keyboards_ == kOnVt; }
  afx_msg void OnKind();
  DECLARE_MESSAGE_MAP()

 private:
  int keyboards_;
  Action first_;
};

/// Gives a function to each key.
class CustomizeKeyboardDialog : public ActionDialog {
 public:
  /// @param map     The keys to change. Cancel keeps them.
  /// @param parent  The owner window.
  CustomizeKeyboardDialog(KeyboardMap& map, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnSelectKey();
  afx_msg void OnSelectChord();
  afx_msg void OnNumLock();
  afx_msg void OnAssign();
  afx_msg void OnResetKey();
  afx_msg void OnResetAll();
  DECLARE_MESSAGE_MAP()

 private:
  KeyChord chord(int index) const;
  void show_key();
  CListBox& chords() { return *static_cast<CListBox*>(GetDlgItem(IDC_CHORDS)); }

  KeyboardMap& result_;
  KeyboardMap map_;
  KeyboardPicture picture_;
};

/// Selects a layout or a keyboard file.
class KeyboardDialog : public ProfileDialog {
 public:
  /// @param profile  The settings to change.
  /// @param folder   The folder for a file without a path.
  /// @param parent   The owner window.
  KeyboardDialog(Profile& profile, CString folder, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnLayout(UINT id);
  afx_msg void OnBrowse();
  afx_msg void OnCustomize();
  DECLARE_MESSAGE_MAP()

 private:
  KeyboardSettings settings();
  CString folder_;
};

}  // namespace openpcomm
