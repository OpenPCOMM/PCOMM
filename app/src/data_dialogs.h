// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the transfer of tables of Db2 for i.
#pragma once

#include <afxwin.h>

#include "../res/resource.h"
#include "dialogs.h"
#include "openpcomm/data_request.h"

namespace openpcomm {

/// The base class of the two dialogs: it has the system, the table and the
/// file on this computer.
class DataDialog : public ProfileDialog {
 public:
  /// Return the settings after OK.
  const DataRequest& request() const { return request_; }

 protected:
  /// @param id       The number of the dialog template.
  /// @param profile  The settings of the session.
  /// @param request  The values that the dialog shows first.
  /// @param folder   The folder that the file dialogs show first.
  /// @param parent   The owner window.
  DataDialog(UINT id, Profile& profile, DataRequest request, CString folder, CWnd* parent)
      : ProfileDialog(id, profile, parent), request_(std::move(request)), folder_(std::move(folder)) {}

  BOOL OnInitDialog() override;
  void OnOK() override;
  /// Return true to send a file.
  virtual bool sends() const = 0;
  /// Show the request in the controls.
  virtual void show();
  /// Put the values of the controls into the request.
  virtual void read();
  /// Return the control with an incorrect value and the message about it.
  /// The number is 0 if all is good.
  virtual std::pair<int, CString> problem();
  /// Enable the controls that the other values use.
  afx_msg virtual void OnChange();
  afx_msg void OnSecure();
  afx_msg void OnBrowse();
  afx_msg void OnFormat();
  afx_msg void OnOpenRequest();
  afx_msg void OnSaveRequest();
  DECLARE_MESSAGE_MAP()

  /// Show UTF-8 text in a control.
  void show_text(int id, const std::string& text);
  /// Return the text of a control in UTF-8.
  std::string text(int id);
  /// Return the number in a control, or -1 if it is not correct.
  int number(int id);
  /// Return the folder for a file without a path.
  const CString& folder() const { return folder_; }

  DataRequest request_;

 private:
  CString folder_;
};

/// Selects a file and the table that gets its rows.
class SendDataDialog final : public DataDialog {
 public:
  SendDataDialog(Profile& profile, DataRequest request, CString folder, CWnd* parent)
      : DataDialog(IDD_DATA_SEND, profile, std::move(request), std::move(folder), parent) {}

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  bool sends() const override { return true; }
  void show() override;
  void read() override;
};

/// Selects the rows of a table and the file that gets them.
class ReceiveDataDialog final : public DataDialog {
 public:
  ReceiveDataDialog(Profile& profile, DataRequest request, CString folder, CWnd* parent)
      : DataDialog(IDD_DATA_RECEIVE, profile, std::move(request), std::move(folder), parent) {}

 protected:
  void OnOK() override;
  bool sends() const override { return false; }
  void show() override;
  void read() override;
  std::pair<int, CString> problem() override;
  void OnChange() override;
};

}  // namespace openpcomm
