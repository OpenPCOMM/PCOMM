// SPDX-License-Identifier: AGPL-3.0-only
// The file transfer of a session window.
#pragma once

#include <afxwin.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dialog.h"
#include "openpcomm/api_types.h"
#include "openpcomm/data_request.h"
#include "openpcomm/profile.h"
#include "openpcomm/transfer_queue.h"

namespace openpcomm {

class DataJob;

/// A file on this computer that a transfer reads or writes. A file that the
/// host sends has a different name until it is complete, thus an error does
/// not destroy the old file.
class LocalFile final : public TransferFile {
 public:
  /// How to open the file.
  enum class Mode { Read, Replace, Append };

  /// @param path   The path.
  /// @param mode   The mode.
  /// @param cause  Gets the cause of an error, in UTF-8.
  /// @return A null pointer if there is an error.
  static std::unique_ptr<LocalFile> open(const CString& path, Mode mode, std::string& cause);

  std::optional<Bytes> read(std::size_t size) override;
  bool write(ByteView data) override;
  bool close(bool good) override;

 private:
  LocalFile(CString path, Mode mode) : path_(std::move(path)), mode_(mode) {}
  CString work_path() const { return mode_ == Mode::Replace ? path_ + _T(".part") : path_; }

  CString path_;
  Mode mode_;
  CFile file_;
  ULONGLONG old_length_ = 0;  ///< The length of a file before the program adds data.
};

/// Return a number of bytes as text for a user.
CString size_text(std::uint64_t bytes);
/// Return the size and the speed of a transfer as text for a user.
/// @param bytes  The number of bytes.
/// @param time   The time of the transfer.
CString progress_text(std::uint64_t bytes, std::chrono::milliseconds time);

/// Shows the progress and the results of a list of files. The transfer also
/// continues when this window is not open.
class TransferStatusDialog : public Dialog {
 public:
  /// Make the window.
  /// @param parent  The session window.
  /// @param stop    The function of the button Stop.
  bool create(CWnd* parent, std::function<void()> stop);
  /// Show the state of the queue.
  /// @param queue  The queue.
  /// @param send   True if the files go to the host.
  void update(const TransferJob& queue, bool send);

 protected:
  void OnOK() override { ShowWindow(SW_HIDE); }
  void OnCancel() override { ShowWindow(SW_HIDE); }
  afx_msg void OnStop() { stop_(); }
  DECLARE_MESSAGE_MAP()

 private:
  void set_text(int id, const CString& text);

  std::function<void()> stop_;
  std::size_t shown_ = 0;  ///< The number of results in the list.
};

/// Does the commands of the menu Transfer.
class TransferController {
 public:
  /// @param frame    The window of the session.
  /// @param profile  The settings of the session.
  /// @param wake     A message that starts run() of the window.
  TransferController(CFrameWnd& frame, Profile& profile, UINT wake)
      : frame_(frame), profile_(profile), wake_message_(wake) {}

  /// Set the function that gives the folder of the profile.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Use a different session. This ends the transfers of the old one.
  void set_session(Session* session);

  /// Return true if this type of session has file transfer.
  bool available() const { return has_settings() || is_data(); }
  /// Return true if the session has settings for file transfer.
  bool has_settings() const { return has_types() || is_vt(); }
  /// Return true if the session uses the transfer types, the translation
  /// table and the host types of IND$FILE.
  bool has_types() const { return profile_.type == SessionType::Display3270; }
  /// Return true while files move.
  bool active() const { return queue_ != nullptr && !queue_->finished(); }
  /// Ask for files and transfer them. During a transfer, show its state.
  /// @param send  True to send.
  void transfer(bool send);
  /// Return true if the host or the database waits for an answer of the
  /// user, who did not get the question yet.
  bool has_request();
  /// Ask the user about the transfer that the host waits for, or about the
  /// certificate of the database.
  void answer_request();
  /// Show the window with the state of the last transfer.
  void show_status();
  /// Return true if there is a transfer to show.
  bool has_status() const { return queue_ != nullptr; }
  /// Continue the work. Call it some times each second.
  /// @param host_changed  True if the host changed the screen.
  void run(bool host_changed = false);

  /// Start a transfer for a program. No window shows.
  /// @param send     True to send.
  /// @param text     The names of the files and the options. Refer to
  ///                 TransferCommand.
  /// @param timeout  The longest wait for the host in seconds, or 0 for the
  ///                 time in the settings.
  ApiResult start_command(bool send, const std::string& text, int timeout);
  /// Return the state of the last transfer for a program.
  ApiProgress progress() const;
  /// Stop the transfer of a program.
  void cancel();

  void types_setup();
  void settings_setup();
  void table_setup();
  /// Select the type of host.
  void use_host(IndFileOptions::Host host) { profile_.transfer.host = host; }
  IndFileOptions::Host host() const { return profile_.transfer.host; }

 private:
  bool is_vt() const { return profile_.type == SessionType::DisplayVt; }
  /// Return true if the session transfers tables of IBM i.
  bool is_data() const { return profile_.type == SessionType::Display5250; }
  std::unique_ptr<TransferJob> ask(bool send);
  std::unique_ptr<TransferJob> ask_modem(bool send, bool requested);
  std::unique_ptr<TransferJob> ask_data(bool send);
  void answer_certificate();
  void start(std::unique_ptr<TransferJob> job, bool send);
  CString local_folder() const;
  bool may_replace(const std::vector<TransferItem>& items) const;
  std::unique_ptr<FileTransfer> make(const TransferItem& item, std::string& cause) const;
  std::unique_ptr<FileTransfer> open(const IndFileTransfer::Options& options, const std::string& local,
                                     std::string& cause) const;

  CFrameWnd& frame_;
  Profile& profile_;
  UINT wake_message_;
  std::function<CString()> folder_;
  Session* session_ = nullptr;
  std::unique_ptr<TransferJob> queue_;
  DataJob* data_ = nullptr;  ///< The same object as queue_, if it moves a table.
  DataRequest requests_[2];  ///< The last values of the dialogs, to receive and to send.
  bool asked_ = false;  ///< True while the user answers a question about a transfer.
  TransferStatusDialog status_;
  bool send_ = true;  ///< The direction of the queue.
  bool canceled_ = false;  ///< A program stopped its transfer.
  bool host_ready_ = false;     ///< The host sent its screen after the last transfer.
  TransferJob::Clock::time_point ended_;  ///< When the last transfer ended.
  DWORD shown_ = 0;   ///< When the status window got its last text.
};

}  // namespace openpcomm
