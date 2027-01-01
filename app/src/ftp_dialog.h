// SPDX-License-Identifier: AGPL-3.0-only
// The window of the FTP client.
#pragma once

#include <afxwin.h>
#include <afxcmn.h>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../res/resource.h"
#include "dialogs.h"
#include "openpcomm/ftp_client.h"

namespace openpcomm {

/// A list of files with three columns. The folders are first.
class FileList {
 public:
  /// Use a control of a dialog.
  /// @param id      The number of the list view. It gets the columns here.
  /// @param dialog  The dialog.
  void attach(int id, CWnd& dialog);
  /// Show the files of a folder.
  void show(std::vector<FtpEntry> entries);
  /// Return the entries that the user selected.
  std::vector<FtpEntry> selected() const;
  /// Return true if there is an entry with a name. Capital and small letters
  /// are different.
  bool contains(const std::string& name) const;

 private:
  CListCtrl control_;
  std::vector<FtpEntry> entries_;
};

/// Shows the files of this computer and of an FTP host, and moves them. The
/// session window has one of these windows, and can operate at the same time.
class FtpDialog final : public ProfileDialog {
 public:
  /// @param profile  The settings of the session. It keeps the last values.
  explicit FtpDialog(Profile& profile) : ProfileDialog(IDD_FTP, profile, nullptr) {}

  /// Show the window. Make it if necessary.
  /// @param parent  The session window.
  /// @param folder  The folder for a session that did not use FTP before.
  void show(CWnd* parent, const CString& folder);
  /// Return true while the program moves files.
  bool active() const { return !work_.empty() || working_; }

 protected:
  BOOL OnInitDialog() override;
  /// The Enter key goes to the folder that the user typed, or opens the
  /// selected file.
  void OnOK() override;
  void OnCancel() override;
  afx_msg void OnDestroy();
  afx_msg void OnTimer(UINT_PTR id);
  afx_msg LRESULT OnNetwork(WPARAM wparam, LPARAM lparam);
  afx_msg void OnSecurity();
  afx_msg void OnConnect();
  afx_msg void OnCertificate();
  afx_msg void OnLocalUp();
  afx_msg void OnHostUp();
  afx_msg void OnLocalOpen(NMHDR* header, LRESULT* result);
  afx_msg void OnHostOpen(NMHDR* header, LRESULT* result);
  afx_msg void OnSend();
  afx_msg void OnReceive();
  afx_msg void OnNewFolder();
  afx_msg void OnRename();
  afx_msg void OnDelete();
  afx_msg void OnHostCommand();
  afx_msg void OnRefresh();
  afx_msg void OnStop();
  DECLARE_MESSAGE_MAP()

 private:
  /// One operation that waits for the host.
  struct Work {
    std::function<bool()> start;  ///< Returns false if the operation cannot start.
    std::string name = {};    ///< The name of the file, if the operation moves one.
    bool lists = false;       ///< True if the operation gets the list of the files.
  };
  using Clock = FtpClient::Clock;

  bool ready() const { return client_ != nullptr && client_->state() == FtpClient::State::Ready; }
  void log(const CString& line);
  void show_log();
  void read_settings();
  void disconnect();
  void run();
  void start_next();
  void complete();
  void failed();
  void add(std::function<void()> start);
  void add_list();
  void update();
  void show_progress();
  void go_local(CString folder);
  void open_local();
  void open_host();
  void transfer(bool send);
  bool may_replace(const std::vector<std::string>& names);
  bool is_text(const std::string& name);
  CString local_path(const std::string& name) const;
  std::optional<std::string> ask_text(const CString& title, const CString& prompt, const std::string& text);

  FileList local_, host_;
  CString folder_;  ///< The folder on this computer.
  std::unique_ptr<FtpClient> client_;
  std::deque<Work> work_;
  Work current_;
  bool working_ = false;  ///< True while current_ operates.
  bool connected_ = false;
  bool running_ = false;  ///< True during run(), because a message box can call it again.
  bool fast_ = false;     ///< True if the timer has a short time.
  Clock::time_point start_{};
  Clock::time_point shown_{};  ///< When the window showed the log and the progress.
  std::deque<CString> new_lines_;
  int shown_state_ = -1;  ///< The state of the controls.
  CString progress_;
  unsigned files_ = 0, done_ = 0;  ///< The number of files of all work, and of the complete files.
  unsigned errors_ = 0;
};

}  // namespace openpcomm
