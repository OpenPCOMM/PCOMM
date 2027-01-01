// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for XMODEM, YMODEM, ZMODEM and Kermit.
#pragma once

#include <afxwin.h>

#include <string>
#include <vector>

#include "../res/resource.h"
#include "dialogs.h"
#include "openpcomm/modem_transfer.h"

namespace openpcomm {

/// The base class of the dialogs for a VT session. Each template has the
/// list of the protocols and the check box for the host command.
class ModemDialog : public ProfileDialog {
 protected:
  using ProfileDialog::ProfileDialog;
  BOOL OnInitDialog() override;
  /// Put the values of the controls into the profile.
  void keep_settings();
  ModemProtocol protocol() { return static_cast<ModemProtocol>(selected_data(IDC_MODEM_PROTOCOL)); }
  /// Ask for a folder and show it in IDC_MODEM_FOLDER.
  afx_msg void OnBrowseFolder();
  DECLARE_MESSAGE_MAP()
};

/// The base class of the dialogs that start a transfer.
class ModemStartDialog : public ModemDialog {
 public:
  /// Return the settings of the transfer.
  const ModemTransfer::Options& options() const { return options_; }

 protected:
  /// @param id         The number of the dialog template.
  /// @param profile    The settings. The dialog changes them.
  /// @param requested  True if the host waits for a ZMODEM transfer.
  /// @param parent     The owner window.
  ModemStartDialog(UINT id, Profile& profile, bool requested, CWnd* parent)
      : ModemDialog(id, profile, parent), requested_(requested) {}
  BOOL OnInitDialog() override;
  void OnOK() override;
  /// Return the usual command for the host.
  virtual std::string usual_command() = 0;
  /// Put the files into the options.
  /// @return False if the user must correct a value.
  virtual bool read_files() = 0;
  /// Show the command for the values of the controls, if the user did not
  /// change it.
  afx_msg virtual void OnChange();
  /// Show a message and go to a control.
  bool refuse(int id, const CString& text);
  DECLARE_MESSAGE_MAP()

  ModemTransfer::Options options_;

 private:
  bool requested_;
  CString made_;  ///< The command that the program made itself.
};

/// Selects the files to send.
class ModemSendDialog final : public ModemStartDialog {
 public:
  /// @param folder  The folder that the file dialog shows first.
  ModemSendDialog(Profile& profile, CString folder, bool requested, CWnd* parent)
      : ModemStartDialog(IDD_MODEM_SEND, profile, requested, parent), folder_(std::move(folder)) {}

 protected:
  std::string usual_command() override;
  bool read_files() override;
  afx_msg void OnAdd();
  afx_msg void OnRemove();
  DECLARE_MESSAGE_MAP()

 private:
  void show_files();

  CString folder_;
  std::vector<std::string> files_;
};

/// Selects the folder for the files of the host.
class ModemReceiveDialog final : public ModemStartDialog {
 public:
  /// @param folder  The folder that the dialog shows first.
  ModemReceiveDialog(Profile& profile, CString folder, bool requested, CWnd* parent)
      : ModemStartDialog(IDD_MODEM_RECEIVE, profile, requested, parent), folder_(std::move(folder)) {}

 protected:
  BOOL OnInitDialog() override;
  std::string usual_command() override;
  bool read_files() override;
  void OnChange() override;

 private:
  CString folder_;
};

/// Changes the settings that stay in the profile.
class ModemSettingsDialog final : public ModemDialog {
 public:
  ModemSettingsDialog(Profile& profile, CWnd* parent) : ModemDialog(IDD_MODEM_SETTINGS, profile, parent) {}

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

}  // namespace openpcomm
