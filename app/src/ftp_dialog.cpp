// SPDX-License-Identifier: AGPL-3.0-only
#include "ftp_dialog.h"

#include "language.h"

#include <algorithm>
#include <utility>

#include "security_dialogs.h"
#include "text.h"
#include "transfers.h"

namespace openpcomm {

namespace {

constexpr UINT kNetworkMessage = WM_APP + 1;
constexpr UINT_PTR kTimer = 1;
constexpr UINT kTimerTime = 100, kBusyTime = 15;  // In milliseconds.
constexpr std::size_t kMostLogLines = 1000;
const TCHAR* const kTitle = N_("FTP Client");

/// How to move a file.
enum FileType { kAutomatic, kText, kBinary };

/// Return the folder above a folder. The folder at the top is its own.
CString folder_above(const CString& folder) {
  CString out = folder_of(folder);
#ifdef _WIN32
  if (out.IsEmpty() || folder.GetLength() <= 3) {
    return folder;
  }
  return out.Right(1) == _T(":") ? out + kPathSeparator : out;
#else
  return out.IsEmpty() ? CString(kPathSeparator) : out;
#endif
}

/// Return the files and the folders in a folder of this computer.
std::vector<FtpEntry> local_entries(const CString& folder) {
  std::vector<FtpEntry> out;
  CFileFind find;
  for (BOOL more = find.FindFile(folder + kPathSeparator + _T("*")); more;) {
    more = find.FindNextFile();
    if (find.IsDots()) {
      continue;
    }
    FtpEntry entry;
    entry.name = window_to_utf8(find.GetFileName());
    entry.folder = find.IsDirectory() != 0;
    if (!entry.folder) {
      entry.size = find.GetLength();
    }
    CTime time;
    if (find.GetLastWriteTime(time)) {
      entry.time = window_to_utf8(time.Format(_T("%Y-%m-%d %H:%M")));
    }
    out.push_back(std::move(entry));
  }
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// FileList

void FileList::attach(int id, CWnd& dialog) {
  control_.SubclassDlgItem(id, &dialog);
  CRect area;
  control_.GetClientRect(&area);
  // The list must not need a horizontal bar when it has a vertical one.
  const int width = area.Width() - ::GetSystemMetrics(SM_CXVSCROLL);
  control_.InsertColumn(0, tr("Name"), LVCFMT_LEFT, width * 35 / 100);
  control_.InsertColumn(1, tr("Size"), LVCFMT_RIGHT, width * 22 / 100);
  control_.InsertColumn(2, tr("Time"), LVCFMT_LEFT, width * 43 / 100);
}

void FileList::show(std::vector<FtpEntry> entries) {
  entries_ = std::move(entries);
  std::ranges::sort(entries_, [](const FtpEntry& a, const FtpEntry& b) {
    return a.folder != b.folder ? a.folder : a.name < b.name;
  });
  control_.SetRedraw(FALSE);
  control_.DeleteAllItems();
  for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
    const FtpEntry& entry = entries_[static_cast<std::size_t>(i)];
    const CString name = utf8_to_window(entry.name);
    control_.InsertItem(i, entry.folder ? _T("[") + name + _T("]") : name);
    if (entry.size) {
      control_.SetItemText(i, 1, size_text(*entry.size));
    }
    control_.SetItemText(i, 2, utf8_to_window(entry.time));
  }
  control_.SetRedraw(TRUE);
  control_.Invalidate();
}

std::vector<FtpEntry> FileList::selected() const {
  std::vector<FtpEntry> out;
  for (int i = control_.GetNextItem(-1, LVNI_SELECTED); i >= 0; i = control_.GetNextItem(i, LVNI_SELECTED)) {
    out.push_back(entries_[static_cast<std::size_t>(i)]);
  }
  return out;
}

bool FileList::contains(const std::string& name) const { return std::ranges::count(entries_, name, &FtpEntry::name) > 0; }

// ---------------------------------------------------------------------------
// FtpDialog: the window

BEGIN_MESSAGE_MAP(FtpDialog, CDialog)
  ON_WM_DESTROY()
  ON_WM_TIMER()
  ON_MESSAGE(kNetworkMessage, OnNetwork)
  ON_CBN_SELCHANGE(IDC_FTP_SECURITY, OnSecurity)
  ON_BN_CLICKED(IDC_FTP_CONNECT, OnConnect)
  ON_BN_CLICKED(IDC_FTP_CERTIFICATE, OnCertificate)
  ON_BN_CLICKED(IDC_FTP_LOCAL_UP, OnLocalUp)
  ON_BN_CLICKED(IDC_FTP_HOST_UP, OnHostUp)
  ON_NOTIFY(NM_DBLCLK, IDC_FTP_LOCAL_LIST, OnLocalOpen)
  ON_NOTIFY(NM_DBLCLK, IDC_FTP_HOST_LIST, OnHostOpen)
  ON_BN_CLICKED(IDC_FTP_SEND, OnSend)
  ON_BN_CLICKED(IDC_FTP_RECEIVE, OnReceive)
  ON_BN_CLICKED(IDC_FTP_NEW, OnNewFolder)
  ON_BN_CLICKED(IDC_FTP_RENAME, OnRename)
  ON_BN_CLICKED(IDC_FTP_DELETE, OnDelete)
  ON_BN_CLICKED(IDC_FTP_COMMAND, OnHostCommand)
  ON_BN_CLICKED(IDC_FTP_REFRESH, OnRefresh)
  ON_BN_CLICKED(IDC_FTP_STOP, OnStop)
END_MESSAGE_MAP()

void FtpDialog::show(CWnd* parent, const CString& folder) {
  if (m_hWnd == nullptr) {
    const CString own = to_window(profile_.ftp.folder);
    folder_ = own.IsEmpty() || ::GetFileAttributes(own) == INVALID_FILE_ATTRIBUTES ? folder : own;
    if (!Create(IDD_FTP, parent)) {
      return;
    }
  }
  ShowWindow(SW_SHOWNORMAL);
  BringWindowToTop();
}

BOOL FtpDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), FALSE);
  const FtpSettings& settings = profile_.ftp;
  shown_state_ = -1;
  add_item(IDC_FTP_SECURITY, _T("TLS"), static_cast<int>(FtpSecurity::Explicit));
  add_item(IDC_FTP_SECURITY, tr("TLS at the start"), static_cast<int>(FtpSecurity::Implicit));
  add_item(IDC_FTP_SECURITY, tr("No security"), static_cast<int>(FtpSecurity::None));
  select_data(IDC_FTP_SECURITY, static_cast<int>(settings.security));
  add_item(IDC_FTP_TYPE, tr("Automatic"), kAutomatic);
  add_item(IDC_FTP_TYPE, tr("Text"), kText);
  add_item(IDC_FTP_TYPE, tr("Binary"), kBinary);
  select_data(IDC_FTP_TYPE, kAutomatic);
  SetDlgItemText(IDC_FTP_HOST, utf8_to_window(settings.host.empty() ? profile_.host : settings.host));
  SetDlgItemInt(IDC_FTP_PORT, static_cast<UINT>(settings.port), FALSE);
  SetDlgItemText(IDC_FTP_USER, utf8_to_window(settings.user));
  local_.attach(IDC_FTP_LOCAL_LIST, *this);
  host_.attach(IDC_FTP_HOST_LIST, *this);
  go_local(folder_);
  update();
  SetTimer(kTimer, kTimerTime, nullptr);
  return TRUE;
}

void FtpDialog::OnDestroy() {
  KillTimer(kTimer);
  disconnect();
  CDialog::OnDestroy();
}

void FtpDialog::OnCancel() {
  if (active() && MessageBox(tr("Files move now. Do you want to stop the transfer?"), tr(kTitle),
                             MB_YESNO | MB_ICONQUESTION) != IDYES) {
    return;
  }
  DestroyWindow();
}

void FtpDialog::OnOK() {
  const CWnd* const focus = GetFocus();
  const int id = focus == nullptr ? 0 : focus->GetDlgCtrlID();
  if (id == IDC_FTP_LOCAL_FOLDER) {
    go_local(trimmed_text(id));
  } else if (id == IDC_FTP_HOST_FOLDER && ready()) {
    const std::string folder = window_to_utf8(trimmed_text(id));
    add([this, folder] { client_->change_folder(folder); });
    add_list();
  } else if (id == IDC_FTP_LOCAL_LIST) {
    open_local();
  } else if (id == IDC_FTP_HOST_LIST) {
    open_host();
  } else if (client_ == nullptr) {
    OnConnect();
  }
}

void FtpDialog::OnTimer(UINT_PTR id) {
  if (id == kTimer) {
    run();
  } else {
    CDialog::OnTimer(id);
  }
}

LRESULT FtpDialog::OnNetwork(WPARAM, LPARAM) {
  run();
  return 0;
}

/// Add a line to the log at the bottom of the window. The user sees it after
/// the next show_log().
void FtpDialog::log(const CString& line) {
  new_lines_.push_back(line);
  if (new_lines_.size() > kMostLogLines) {
    new_lines_.pop_front();
  }
}

/// Show the new lines of the log together, because each change of the control
/// needs more time than the transfer of a small file.
void FtpDialog::show_log() {
  if (new_lines_.empty()) {
    return;
  }
  auto& lines = *static_cast<CListBox*>(GetDlgItem(IDC_FTP_LOG));
  lines.SetRedraw(FALSE);
  for (const CString& line : new_lines_) {
    lines.AddString(line);
  }
  new_lines_.clear();
  while (lines.GetCount() > static_cast<int>(kMostLogLines)) {
    lines.DeleteString(0);
  }
  lines.SetTopIndex(lines.GetCount() - 1);
  lines.SetRedraw(TRUE);
  lines.Invalidate();
}

/// Enable the controls that have a function in the current state.
void FtpDialog::update() {
  const bool connected = connected_ && client_ != nullptr;
  const int state = (client_ != nullptr) + 2 * connected + 4 * active();
  if (std::exchange(shown_state_, state) == state) {
    return;
  }
  for (const int id : {IDC_FTP_HOST, IDC_FTP_PORT, IDC_FTP_SECURITY, IDC_FTP_USER}) {
    GetDlgItem(id)->EnableWindow(client_ == nullptr);
  }
  for (const int id : {IDC_FTP_HOST_FOLDER, IDC_FTP_HOST_UP, IDC_FTP_SEND, IDC_FTP_RECEIVE, IDC_FTP_NEW, IDC_FTP_RENAME,
                       IDC_FTP_DELETE, IDC_FTP_COMMAND}) {
    GetDlgItem(id)->EnableWindow(connected && !active());
  }
  GetDlgItem(IDC_FTP_CERTIFICATE)->EnableWindow(connected);
  GetDlgItem(IDC_FTP_STOP)->EnableWindow(active());
  SetDlgItemText(IDC_FTP_CONNECT, client_ == nullptr ? tr("Co&nnect") : tr("Disco&nnect"));
}

void FtpDialog::show_progress() {
  CString text;
  if (client_ == nullptr) {
    text = tr("There is no connection.");
  } else if (!connected_) {
    text = tr("The program connects.");
  } else if (working_ && !current_.name.empty()) {
    text = tr("File %1 of %2", done_ + 1, files_) + _T(": ");
    const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_);
    text += utf8_to_window(current_.name) + _T(": ") + progress_text(client_->bytes(), time);
  } else if (active()) {
    text = tr("The host works.");
  } else if (files_ > 0) {
    text = tr("%1 of %2 files are complete.", done_ - errors_, files_);
  } else {
    text = tr("Ready.");
  }
  if (text != progress_) {
    progress_ = text;
    SetDlgItemText(IDC_FTP_PROGRESS, text);
  }
}

/// Ask for a text.
/// @param text  The text that the user can change.
/// @return No value if the user does not answer.
std::optional<std::string> FtpDialog::ask_text(const CString& title, const CString& prompt, const std::string& text) {
  PasswordDialog dialog(title, prompt, tr("Cancel"), this);
  dialog.set_visible(true);
  dialog.set_text(utf8_to_window(text));
  if (dialog.DoModal() != IDOK || dialog.text().IsEmpty()) {
    return std::nullopt;
  }
  return window_to_utf8(dialog.text());
}

// ---------------------------------------------------------------------------
// The connection

/// Use the usual port for the security, if the user did not select one.
void FtpDialog::OnSecurity() {
  const UINT port = GetDlgItemInt(IDC_FTP_PORT, nullptr, FALSE);
  if (port == FtpSettings::kPort || port == FtpSettings::kImplicitPort) {
    SetDlgItemInt(IDC_FTP_PORT,
                  static_cast<UINT>(FtpSettings::usual_port(static_cast<FtpSecurity>(selected_data(IDC_FTP_SECURITY)))), FALSE);
  }
}

/// Put the values of the controls into the profile.
void FtpDialog::read_settings() {
  FtpSettings& settings = profile_.ftp;
  const std::string host = window_to_utf8(trimmed_text(IDC_FTP_HOST));
  if (host != (settings.host.empty() ? profile_.host : settings.host)) {
    settings.trusted_certificate.clear();  // The user trusted the certificate of a different host.
  }
  settings.host = host;
  settings.port = static_cast<int>(GetDlgItemInt(IDC_FTP_PORT, nullptr, FALSE));
  settings.security = static_cast<FtpSecurity>(selected_data(IDC_FTP_SECURITY));
  settings.user = window_to_utf8(trimmed_text(IDC_FTP_USER));
}

void FtpDialog::OnConnect() {
  if (client_ != nullptr) {
    disconnect();
    log(tr("The connection is closed."));
    update();
    return;
  }
  const auto refuse = [this](int id, const TCHAR* text) {
    MessageBox(text, tr(kTitle), MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
  };
  const UINT port = GetDlgItemInt(IDC_FTP_PORT, nullptr, FALSE);
  if (trimmed_text(IDC_FTP_HOST).IsEmpty()) {
    return refuse(IDC_FTP_HOST, tr("Type the name or the address of the host."));
  }
  if (port < 1 || port > 65535) {
    return refuse(IDC_FTP_PORT, tr("The port must be a number from 1 to 65535."));
  }
  if (trimmed_text(IDC_FTP_USER).IsEmpty()) {
    return refuse(IDC_FTP_USER, tr("Type your user ID. For a host with public files, type anonymous."));
  }
  read_settings();
  const FtpSettings& settings = profile_.ftp;
  const bool anonymous = settings.user == "anonymous";
  if (settings.security == FtpSecurity::None && !anonymous &&
      MessageBox(tr("Without TLS, other computers on the network can read your password and the files. Continue?"),
                 tr(kTitle), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) {
    return;
  }
  FtpLogin login{.host = settings.host, .port = settings.port, .security = settings.security, .user = settings.user,
                 .password = "guest", .tls = profile_.tls};
  login.tls.trusted_certificate = settings.trusted_certificate;
  if (!anonymous) {
    PasswordDialog password(tr("Password"),
                            tr("Type the password of %1 on %2. The program does not save it.",
                               utf8_to_window(settings.user), utf8_to_window(settings.host)),
                            tr("Cancel"), this);
    if (password.DoModal() != IDOK) {
      return;
    }
    login.password = window_to_utf8(password.text());
  }
  client_ = std::make_unique<FtpClient>(std::move(login));
  client_->set_window(m_hWnd, kNetworkMessage);
  client_->set_log([this](bool sent, const std::string& line) { log((sent ? _T("> ") : _T("< ")) + utf8_to_window(line)); });
  client_->open();
  update();
}

/// End the connection and forget the work.
void FtpDialog::disconnect() {
  work_.clear();
  working_ = connected_ = false;
  files_ = done_ = errors_ = 0;
  client_.reset();
  host_.show({});
  SetDlgItemText(IDC_FTP_HOST_FOLDER, _T(""));
}

void FtpDialog::OnCertificate() {
  if (client_ == nullptr) {
    return;
  }
  const TlsInfo info = client_->info();
  CString text = tr("The connection is secure. This computer trusts the certificate of the host.");
  if (profile_.ftp.security == FtpSecurity::None) {
    text = tr("This connection has no security. Other computers on the network can read the files and the password.");
  } else if (info.trusted_by_user) {
    text =
        tr("The connection uses encryption, but the certificate of the host has a problem. You decided to trust it.");
  }
  HostCertificateDialog(text, info, false, this).DoModal();
}

/// Show why the connection ended. If its certificate has a problem, ask the
/// user and connect again.
void FtpDialog::failed() {
  const TlsProblem problem = client_->problem();
  if (is_certificate_problem(problem)) {
    const TlsInfo info = client_->info();
    const CertificateAnswer answer = ask_certificate(problem, profile_.ftp.host, info, this);
    // The user can disconnect or close the window while the question is open.
    if (client_ == nullptr) {
      return;
    }
    if (answer != CertificateAnswer::No) {
      if (answer == CertificateAnswer::Always) {
        profile_.ftp.trusted_certificate = info.certificate.fingerprint;
      }
      client_->trust(info.certificate.fingerprint);
      client_->open();
      return;
    }
  }
  const CString message = translated(client_->message());
  log(tr("Error: %1", message));
  disconnect();
  update();
  if (!is_certificate_problem(problem)) {
    MessageBox(message, tr(kTitle), MB_ICONEXCLAMATION);
  }
}

// ---------------------------------------------------------------------------
// The work

/// Move the data that is ready, and start the next operation.
void FtpDialog::run() {
  using State = FtpClient::State;
  // Many network messages can come before the first message of the timer.
  if (const auto time = Clock::now(); !active() || time - shown_ >= std::chrono::milliseconds(kTimerTime)) {
    shown_ = time;
    show_log();
    show_progress();
  }
  if (running_ || client_ == nullptr) {
    return;
  }
  running_ = true;
  const auto bytes = client_->bytes();
  client_->run(Clock::now());
  if (client_->state() == State::Failed) {
    failed();
  } else if (client_->state() == State::Ready) {
    if (!std::exchange(connected_, true)) {
      log(tr("The connection is open."));
      add_list();
    }
    if (std::exchange(working_, false)) {
      complete();
    }
    start_next();
  }
  running_ = false;
  // Not all systems tell when the network can take more data.
  if (client_ != nullptr && client_->state() == State::Busy && client_->bytes() != bytes) {
    PostMessage(kNetworkMessage);
  }
  if (std::exchange(fast_, active()) != active()) {
    SetTimer(kTimer, active() ? kBusyTime : kTimerTime, nullptr);
  }
}

/// Start the operation at the front of the list.
void FtpDialog::start_next() {
  while (!working_ && !work_.empty()) {
    current_ = std::move(work_.front());
    work_.pop_front();
    start_ = Clock::now();
    working_ = true;
    if (!current_.start()) {
      working_ = false;
      ++done_;
      ++errors_;
    } else if (client_->state() == FtpClient::State::Ready) {
      // The client refused the operation, for example because of the name.
      working_ = false;
      complete();
    }
  }
  update();
}

/// Show the result of the operation that ended.
void FtpDialog::complete() {
  const bool good = client_->good();
  const CString name = utf8_to_window(current_.name);
  if (!current_.name.empty()) {
    ++done_;
    errors_ += !good;
  }
  if (!good) {
    log(tr("Error: %1", (name.IsEmpty() ? CString() : name + _T(": ")) + translated(client_->message())));
  } else if (!name.IsEmpty()) {
    const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_);
    log(_T("OK: ") + name + _T(": ") + (progress_text(client_->bytes(), time)));
  }
  if (current_.lists) {
    host_.show(good ? client_->entries() : std::vector<FtpEntry>{});
    go_local(folder_);
  }
  SetDlgItemText(IDC_FTP_HOST_FOLDER, utf8_to_window(client_->folder()));
}

/// Add an operation that does not move a file.
void FtpDialog::add(std::function<void()> start) {
  work_.push_back({.start = [start = std::move(start)] {
    start();
    return true;
  }});
}

/// Get the files of the folder after all other work.
void FtpDialog::add_list() {
  add([this] { client_->list(); });
  work_.back().lists = true;
  update();
}

void FtpDialog::OnStop() {
  if (client_ == nullptr) {
    return;
  }
  // The list of the files also shows which files are complete.
  const bool moved = files_ > 0;
  work_.clear();
  client_->stop();
  if (moved) {
    add_list();
  }
}

// ---------------------------------------------------------------------------
// The files

CString FtpDialog::local_path(const std::string& name) const {
  const bool ends = folder_.Right(1) == CString(kPathSeparator);
  return folder_ + (ends ? CString() : CString(kPathSeparator)) + utf8_to_window(name);
}

/// Show a folder of this computer. An incorrect folder has no function.
void FtpDialog::go_local(CString folder) {
#ifdef _WIN32
  if (folder.Right(1) == _T(":")) {
    folder += kPathSeparator;
  }
#endif
  const DWORD attributes = ::GetFileAttributes(folder);
  if (folder.IsEmpty() || attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    MessageBox(tr("This folder is not there: %1", folder), tr(kTitle), MB_ICONEXCLAMATION);
  } else {
    if (folder != folder_) {
      profile_.ftp.folder = from_window(folder);
    }
    folder_ = folder;
    local_.show(local_entries(folder_));
  }
  SetDlgItemText(IDC_FTP_LOCAL_FOLDER, folder_);
}

void FtpDialog::OnLocalUp() { go_local(folder_above(folder_)); }

void FtpDialog::OnHostUp() {
  add([this] { client_->go_up(); });
  add_list();
}

/// Open the selected folder, or send the selected file.
void FtpDialog::open_local() {
  const auto files = local_.selected();
  if (files.size() == 1 && files[0].folder) {
    go_local(local_path(files[0].name));
  } else if (ready() && !active()) {
    transfer(true);
  }
}

/// Open the selected folder, or receive the selected file.
void FtpDialog::open_host() {
  if (!ready() || active()) {
    return;
  }
  const auto files = host_.selected();
  if (files.size() == 1 && files[0].folder) {
    add([this, name = files[0].name] { client_->change_folder(name); });
    add_list();
  } else {
    transfer(false);
  }
}

void FtpDialog::OnLocalOpen(NMHDR*, LRESULT* result) {
  open_local();
  *result = 0;
}

void FtpDialog::OnHostOpen(NMHDR*, LRESULT* result) {
  open_host();
  *result = 0;
}

void FtpDialog::OnSend() { transfer(true); }
void FtpDialog::OnReceive() { transfer(false); }

/// Return true if the program must change the ends of the lines of a file.
bool FtpDialog::is_text(const std::string& name) {
  const int type = selected_data(IDC_FTP_TYPE);
  return type == kText || (type == kAutomatic && is_text_name(name));
}

/// Ask the user if the program can replace files.
/// @param names  The names of the files that are there already.
bool FtpDialog::may_replace(const std::vector<std::string>& names) {
  if (names.empty()) {
    return true;
  }
  CString text;
  if (names.size() == 1) {
    text = tr("%1 is there already. Replace it?", utf8_to_window(names[0]));
  } else {
    text = tr("%1 of the files are there already. Replace them?", names.size());
  }
  return MessageBox(text, tr(kTitle), MB_ICONQUESTION | MB_YESNO) == IDYES;
}

/// Move the selected files.
/// @param send  True to send them to the host.
void FtpDialog::transfer(bool send) {
  struct Pair {
    std::string from, to;
  };
  std::vector<Pair> files;
  std::vector<std::string> old;
  const auto selected = (send ? local_ : host_).selected();
  const bool ask = IsDlgButtonChecked(IDC_FTP_ASK) != 0;
  for (const FtpEntry& entry : selected) {
    if (entry.folder) {
      continue;
    }
    std::string name = send ? entry.name : safe_file_name(entry.name);
    if (ask) {
      const auto typed = ask_text(send ? tr("Send File") : tr("Receive File"),
                                  tr("Type the new name of %1.", utf8_to_window(entry.name)), name);
      if (!typed) {
        return;
      }
      name = send ? *typed : safe_file_name(*typed);
    }
    if (send ? host_.contains(name) : ::GetFileAttributes(local_path(name)) != INVALID_FILE_ATTRIBUTES) {
      old.push_back(name);
    }
    files.push_back({entry.name, std::move(name)});
  }
  if (files.empty()) {
    MessageBox(selected.empty()
                   ? tr("Select the files first.")
                   : tr("The program does not move a complete folder. Open the folder and select the files."),
               kTitle, MB_ICONINFORMATION);
    return;
  }
  // The user can close the connection while a question is open.
  if (!may_replace(old) || !ready()) {
    return;
  }
  files_ = static_cast<unsigned>(files.size());
  done_ = errors_ = 0;
  for (const Pair& file : files) {
    const auto start = [this, send, file, text = is_text(file.from)] {
      std::string cause;
      const CString path = local_path(send ? file.from : file.to);
      auto local = LocalFile::open(path, send ? LocalFile::Mode::Read : LocalFile::Mode::Replace, cause);
      if (local == nullptr) {
        log(tr("Error: %1", path + _T(": ") + translated(cause)));
        return false;
      }
      if (send) {
        client_->send(file.to, std::move(local), text);
      } else {
        client_->receive(file.from, std::move(local), text);
      }
      return true;
    };
    work_.push_back({.start = start, .name = file.from});
  }
  add_list();
}

void FtpDialog::OnNewFolder() {
  const auto name = ask_text(tr("New Folder"), tr("Type the name of the new folder on the host."), "");
  if (name && ready()) {
    add([this, name = *name] { client_->make_folder(name); });
    add_list();
  }
}

void FtpDialog::OnRename() {
  const auto files = host_.selected();
  if (files.size() != 1) {
    MessageBox(tr("Select one file or folder of the host first."), tr(kTitle), MB_ICONINFORMATION);
    return;
  }
  const std::string old = files[0].name;
  const auto name = ask_text(tr("Rename"), tr("Type the new name of %1.", utf8_to_window(old)), old);
  if (name && *name != old && ready()) {
    add([this, old, name = *name] { client_->rename(old, name); });
    add_list();
  }
}

void FtpDialog::OnDelete() {
  const auto files = host_.selected();
  if (files.empty()) {
    MessageBox(tr("Select the files of the host first."), tr(kTitle), MB_ICONINFORMATION);
    return;
  }
  CString text;
  if (files.size() == 1) {
    text = tr("The program deletes %1 on the host. You cannot undo this. Continue?", utf8_to_window(files[0].name));
  } else {
    text = tr("The program deletes %1 files and folders on the host. You cannot undo this. Continue?", files.size());
  }
  if (MessageBox(text, tr(kTitle), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES || !ready()) {
    return;
  }
  for (const FtpEntry& file : files) {
    add([this, file] { client_->remove(file); });
  }
  add_list();
}

void FtpDialog::OnHostCommand() {
  const auto line = ask_text(tr("Command"), tr("Type a command for the host, for example SITE RECFM=FB LRECL=80."), "");
  if (line && ready()) {
    add([this, line = *line] { client_->command(line); });
    add_list();
  }
}

void FtpDialog::OnRefresh() {
  go_local(folder_);
  if (ready() && !active()) {
    add_list();
  }
}

}  // namespace openpcomm
