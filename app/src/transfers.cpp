// SPDX-License-Identifier: AGPL-3.0-only
#include "transfers.h"

#include <algorithm>
#include <utility>

#include "../res/resource.h"
#include "data_dialogs.h"
#include "data_job.h"
#include "dialogs.h"
#include "modem_dialogs.h"
#include "openpcomm/transfer_command.h"
#include "security_dialogs.h"
#include "text.h"
#include "transfer_dialogs.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// LocalFile

std::unique_ptr<LocalFile> LocalFile::open(const CString& path, Mode mode, std::string& cause) {
  std::unique_ptr<LocalFile> out(new LocalFile(path, mode));
  UINT flags = CFile::modeRead | CFile::shareDenyWrite;
  if (mode == Mode::Replace) {
    flags = CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive;
  } else if (mode == Mode::Append) {
    flags = CFile::modeCreate | CFile::modeNoTruncate | CFile::modeWrite | CFile::shareExclusive;
  }
  if (!out->file_.Open(out->work_path(), flags)) {
    cause = mode == Mode::Read ? "The program cannot read the file." : "The program cannot write the file.";
    return nullptr;
  }
  if (mode == Mode::Append) {
    out->old_length_ = out->file_.SeekToEnd();
  }
  return out;
}

std::optional<Bytes> LocalFile::read(std::size_t size) {
  Bytes out(size);
  try {
    out.resize(file_.Read(out.data(), static_cast<UINT>(size)));
    return out;
  } catch (CFileException* error) {
    error->Delete();
    return std::nullopt;
  }
}

bool LocalFile::write(ByteView data) {
  try {
    file_.Write(data.data(), static_cast<UINT>(data.size()));
    return true;
  } catch (CFileException* error) {
    error->Delete();
    return false;
  }
}

bool LocalFile::close(bool good) {
  try {
    if (!good && mode_ == Mode::Append) {
      file_.SetLength(old_length_);
    }
    file_.Close();
  } catch (CFileException* error) {
    error->Delete();
    file_.Abort();
    good = false;
  }
  if (mode_ != Mode::Replace) {
    return good || mode_ == Mode::Read;
  }
  if (good) {
    ::DeleteFile(path_);
    good = ::MoveFile(work_path(), path_) != FALSE;
  } else {
    ::DeleteFile(work_path());
  }
  return good;
}

// ---------------------------------------------------------------------------
// TransferStatusDialog

CString size_text(std::uint64_t bytes) {
  constexpr std::uint64_t kKilo = 1024;
  CString out;
  if (bytes < 10 * kKilo) {
    out.Format(_T("%u bytes"), static_cast<unsigned>(bytes));
  } else if (bytes < 10 * kKilo * kKilo) {
    out.Format(_T("%u KB"), static_cast<unsigned>(bytes / kKilo));
  } else {
    out.Format(_T("%u MB"), static_cast<unsigned>(bytes / kKilo / kKilo));
  }
  return out;
}

CString progress_text(std::uint64_t bytes, std::chrono::milliseconds time) {
  const auto count = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(time.count()));
  CString seconds;
  seconds.Format(_T("%u.%u s"), static_cast<unsigned>(count / 1000), static_cast<unsigned>(count % 1000 / 100));
  return size_text(bytes) + _T(" in ") + seconds + _T(" (") + size_text(bytes * 1000 / count) + _T("/s)");
}

BEGIN_MESSAGE_MAP(TransferStatusDialog, CDialog)
  ON_BN_CLICKED(IDC_TRANSFER_STOP, OnStop)
END_MESSAGE_MAP()

bool TransferStatusDialog::create(CWnd* parent, std::function<void()> stop) {
  stop_ = std::move(stop);
  shown_ = 0;
  if (m_hWnd != nullptr) {
    static_cast<CListBox*>(GetDlgItem(IDC_TRANSFER_RESULTS))->ResetContent();
    return true;
  }
  return Create(IDD_TRANSFER_STATUS, parent) != FALSE;
}

/// Change a text only if it is different, because the window blinks.
void TransferStatusDialog::set_text(int id, const CString& text) {
  CString old;
  GetDlgItemText(id, old);
  if (old != text) {
    SetDlgItemText(id, text);
  }
}

void TransferStatusDialog::update(const TransferJob& queue, bool send) {
  using State = TransferJob::State;
  const auto& entries = queue.entries();
  auto& results = *static_cast<CListBox*>(GetDlgItem(IDC_TRANSFER_RESULTS));
  for (; shown_ < queue.current(); ++shown_) {
    const TransferJob::Entry& entry = entries[shown_];
    const CString name = to_window(send ? entry.item.local : entry.item.host);
    const bool good = entry.state == State::Complete;
    results.AddString((good ? _T("OK: ") : _T("Error: ")) + name + _T(": ") +
                      (good ? progress_text(entry.bytes, entry.time) : to_window(entry.message)));
    results.SetCurSel(results.GetCount() - 1);
  }
  const bool finished = queue.finished();
  CString title;
  if (finished) {
    title.Format(_T("%u of %u files are complete."), static_cast<unsigned>(queue.count(State::Complete)),
                 static_cast<unsigned>(entries.size()));
  } else {
    title.Format(_T("File %u of %u"), static_cast<unsigned>(queue.current() + 1), static_cast<unsigned>(entries.size()));
  }
  const TransferJob::Entry& entry = entries[std::min(queue.current(), entries.size() - 1)];
  SetWindowText(send ? _T("Send File Status") : _T("Receive File Status"));
  set_text(IDC_TRANSFER_COUNT, title);
  set_text(IDC_TRANSFER_LOCAL, to_window(entry.item.local));
  set_text(IDC_TRANSFER_HOST, to_window(entry.item.host));
  set_text(IDC_TRANSFER_PROGRESS, progress_text(entry.bytes, entry.time));
  set_text(IDC_TRANSFER_MESSAGE, to_window(entry.message));
  GetDlgItem(IDC_TRANSFER_STOP)->EnableWindow(!finished);
}

// ---------------------------------------------------------------------------
// TransferController

void TransferController::set_session(Session* session) {
  session_ = session;
  data_ = nullptr;
  queue_.reset();
  if (status_.m_hWnd != nullptr) {
    status_.ShowWindow(SW_HIDE);
  }
}

/// Return the folder for files without a path.
CString TransferController::local_folder() const {
  const CString own = to_window(profile_.transfer.folder);
  return own.IsEmpty() ? folder_() : with_folder(own, folder_());
}

/// Ask the user if the program can replace the files that are there.
bool TransferController::may_replace(const std::vector<TransferItem>& items) const {
  std::vector<CString> old;
  for (const TransferItem& item : items) {
    const TransferType* const type = profile_.transfer.find_type(item.type);
    const CString path = with_folder(to_window(item.local), local_folder());
    if ((type == nullptr || !type->options.append) && ::GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES) {
      old.push_back(path);
    }
  }
  if (old.empty()) {
    return true;
  }
  CString text;
  if (old.size() == 1) {
    text = old[0] + _T(" is there already. Replace it?");
  } else {
    text.Format(_T("%u of the files are there already. Replace them?"), static_cast<unsigned>(old.size()));
  }
  return frame_.MessageBox(text, _T("Receive File"), MB_ICONQUESTION | MB_YESNO) == IDYES;
}

/// Open a file and make its transfer.
std::unique_ptr<FileTransfer> TransferController::make(const TransferItem& item, std::string& cause) const {
  auto options = profile_.transfer.options(send_, item, profile_.code_page);
  if (!options) {
    cause = "The transfer type is not known.";
    return nullptr;
  }
  return open(*options, item.local, cause);
}

/// Open a file on this computer and make its transfer.
/// @param local  The path.
/// @param cause  Gets the cause of an error.
std::unique_ptr<FileTransfer> TransferController::open(const IndFileTransfer::Options& options, const std::string& local,
                                                       std::string& cause) const {
  auto local_options = options;
#ifndef _WIN32
  local_options.text.local_line_feed = true;
#endif
  const auto mode = options.send ? LocalFile::Mode::Read : options.file.append ? LocalFile::Mode::Append : LocalFile::Mode::Replace;
  auto file = LocalFile::open(with_folder(to_window(local), local_folder()), mode, cause);
  return file == nullptr ? nullptr : std::make_unique<IndFileTransfer>(local_options, std::move(file));
}

ApiResult TransferController::start_command(bool send, const std::string& text, int timeout) {
  if (!has_types()) {
    return ApiResult::NotSupported;
  }
  const auto command = TransferCommand::parse(text);
  if (session_ == nullptr || !command) {
    return session_ == nullptr ? ApiResult::NoSession : ApiResult::BadParameter;
  }
  if (active()) {
    return ApiResult::Busy;
  }
  if (send && ::GetFileAttributes(with_folder(to_window(command->local), local_folder())) == INVALID_FILE_ATTRIBUTES) {
    return ApiResult::NotFound;
  }
  // Use the settings of the session, but the options of the command.
  const TransferItem item{command->local, command->host, profile_.transfer.types.empty() ? "" : profile_.transfer.types.front().name};
  auto options = profile_.transfer.options(send, item, profile_.code_page);
  if (!options) {
    return ApiResult::Failed;
  }
  const IndFileOptions::Host host = options->file.host;
  options->file = command->options;
  options->file.host = host;
  options->text.lines = command->options.lines;
  options->clear = command->clear.value_or(options->clear);
  if (const int seconds = command->timeout > 0 ? command->timeout : timeout; seconds > 0) {
    options->timeout = std::chrono::seconds(seconds);
  }
  send_ = send;
  canceled_ = false;
  queue_ = std::make_unique<TransferQueue>(
      *session_, std::vector{item},
      [this, options = *options](const TransferItem& file, std::string& cause) { return open(options, file.local, cause); },
      std::chrono::milliseconds(0));
  data_ = nullptr;
  if (status_.m_hWnd != nullptr) {
    status_.create(&frame_, [this] { cancel(); });
  }
  run();
  return ApiResult::Ok;
}

ApiProgress TransferController::progress() const {
  using State = ApiProgress::State;
  if (queue_ == nullptr) {
    return {};
  }
  const TransferJob::Entry& entry = queue_->entries().back();
  // The program can send the next command at once, thus wait for the screen
  // that the host sends after the transfer.
  constexpr std::chrono::seconds kLongest{1};
  const bool ready = host_ready_ || TransferJob::Clock::now() - ended_ > kLongest;
  return {!queue_->finished() || !ready                   ? State::Running
          : canceled_                                     ? State::Cancelled
          : entry.state == TransferJob::State::Complete   ? State::Complete
                                                          : State::Failed,
          entry.bytes, entry.message};
}

void TransferController::cancel() {
  if (active()) {
    canceled_ = true;
    queue_->stop();
  }
}

/// Ask for the files of a 3270 session.
/// @return No object if there is nothing to do.
std::unique_ptr<TransferJob> TransferController::ask(bool send) {
  TransferDialog dialog(profile_, send, local_folder(), &frame_);
  if (dialog.DoModal() != IDOK || session_ == nullptr || (!send && !may_replace(dialog.items()))) {
    return nullptr;
  }
  return std::make_unique<TransferQueue>(
      *session_, dialog.items(), [this](const TransferItem& item, std::string& cause) { return make(item, cause); },
      std::chrono::milliseconds(profile_.transfer.pause));
}

/// Ask for the files of a VT session.
/// @param requested  True if the host waits for the transfer.
/// @return No object if there is nothing to do.
std::unique_ptr<TransferJob> TransferController::ask_modem(bool send, bool requested) {
  std::unique_ptr<ModemStartDialog> dialog;
  if (send) {
    dialog = std::make_unique<ModemSendDialog>(profile_, local_folder(), requested, &frame_);
  } else {
    dialog = std::make_unique<ModemReceiveDialog>(profile_, local_folder(), requested, &frame_);
  }
  if (dialog->DoModal() != IDOK || session_ == nullptr) {
    return nullptr;
  }
  std::vector<TransferItem> items;
  for (const std::string& file : dialog->options().files) {
    items.push_back({file, from_window(file_name_of(to_window(file))), {}});
  }
  if (!send) {
    items.push_back({dialog->options().folder, {}, {}});
  }
  // The thread of the transfer wakes the window when it has data.
  const HWND window = frame_.m_hWnd;
  return std::make_unique<TransferBatch>(
      *session_, items, std::make_unique<ModemTransfer>(dialog->options(), [window, message = wake_message_] {
        ::PostMessage(window, message, 0, 0);
      }));
}

/// Ask for a table and a file of a 5250 session.
/// @return No object if there is nothing to do.
std::unique_ptr<TransferJob> TransferController::ask_data(bool send) {
  DataRequest& request = requests_[send];
  if (request.host.empty()) {
    request.host = profile_.host;
    request.user = profile_.sign_on.user;
    request.binary_ccsid = profile_.code_page;
  }
  std::unique_ptr<DataDialog> dialog;
  if (send) {
    dialog = std::make_unique<SendDataDialog>(profile_, request, local_folder(), &frame_);
  } else {
    dialog = std::make_unique<ReceiveDataDialog>(profile_, request, local_folder(), &frame_);
  }
  if (dialog->DoModal() != IDOK) {
    return nullptr;
  }
  request = dialog->request();
  PasswordDialog password(_T("Password"), _T("Type the password of ") + utf8_to_window(request.user) + _T(" on ") +
                          utf8_to_window(request.host) + _T(". The program does not save it."), _T("Cancel"), &frame_);
  if (password.DoModal() != IDOK || session_ == nullptr) {
    return nullptr;
  }
  auto job = std::make_unique<DataJob>(
      *session_, DataJob::Options{send, request, window_to_utf8(password.text()), profile_.tls,
                                  with_folder(to_window(request.file), local_folder()), frame_.m_hWnd, wake_message_});
  data_ = job.get();
  return job;
}

/// Ask the user if the program can use the certificate of the database.
void TransferController::answer_certificate() {
  const CertificateAnswer answer = ask_certificate(data_->problem(), data_->host(), data_->info(), &frame_);
  // The user can close the session while the question is open.
  if (data_ == nullptr || !data_->asks()) {
    return;
  }
  if (answer == CertificateAnswer::Always) {
    requests_[send_].trusted_certificate = data_->info().certificate.fingerprint;
  }
  data_->answer(answer != CertificateAnswer::No);
  show_status();  // The question was in front of the window.
}

void TransferController::transfer(bool send) {
  if (active()) {
    show_status();
  } else {
    start(is_vt() ? ask_modem(send, false) : is_data() ? ask_data(send) : ask(send), send);
  }
}

/// Show the status window for new work.
/// @param job   The work, or nullptr if the user canceled the dialog.
/// @param send  True if the files go to the host.
void TransferController::start(std::unique_ptr<TransferJob> job, bool send) {
  if (job == nullptr) {
    return;
  }
  send_ = send;
  queue_ = std::move(job);
  if (status_.create(&frame_, [this] {
        if (queue_ != nullptr) {
          queue_->stop();
        }
      })) {
    status_.update(*queue_, send_);
    show_status();
  }
}

bool TransferController::has_request() {
  return !asked_ && session_ != nullptr &&
         ((data_ != nullptr && data_->asks()) || session_->transfer_request() != ZmodemDetector::Request::None);
}

void TransferController::answer_request() {
  if (!has_request()) {
    return;
  }
  asked_ = true;
  if (data_ != nullptr && data_->asks()) {
    answer_certificate();
    asked_ = false;
    return;
  }
  const bool send = session_->transfer_request() == ZmodemDetector::Request::HostReceives;
  start(ask_modem(send, true), send);
  // After a start, there is no request. Else the host must stop its program.
  if (session_ != nullptr) {
    session_->refuse_transfer();
  }
  asked_ = false;
}

void TransferController::show_status() {
  if (status_.m_hWnd != nullptr) {
    status_.ShowWindow(SW_SHOWNORMAL);
    status_.BringWindowToTop();
  }
}

void TransferController::run(bool host_changed) {
  constexpr DWORD kRefresh = 200;  // In milliseconds.
  if (queue_ == nullptr || queue_->finished()) {
    host_ready_ = host_ready_ || host_changed;
    return;
  }
  host_ready_ = false;
  ended_ = TransferJob::Clock::now();
  const bool changed = queue_->tick(TransferJob::Clock::now());
  if (const DWORD now = ::GetTickCount(); status_.m_hWnd != nullptr && (changed || now - shown_ >= kRefresh)) {
    shown_ = now;
    status_.update(*queue_, send_);
  }
}

void TransferController::types_setup() { TransferTypesDialog(profile_, &frame_).DoModal(); }
void TransferController::settings_setup() {
  if (is_vt()) {
    ModemSettingsDialog(profile_, &frame_).DoModal();
  } else {
    TransferSettingsDialog(profile_, &frame_).DoModal();
  }
}
void TransferController::table_setup() { TranslationDialog(profile_, &frame_).DoModal(); }

}  // namespace openpcomm
