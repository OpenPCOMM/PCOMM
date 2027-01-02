// SPDX-License-Identifier: AGPL-3.0-only
// The start of the program and the list of the sessions.
#include "app.h"

#include <afxdlgs.h>
#include <afxpriv.h>
#include <shlobj.h>

#include <algorithm>

#include "../res/resource.h"
#include "dialogs.h"
#include "help.h"
#include "language.h"
#include "openpcomm/profile.h"
#include "policies.h"
#include "session_frame.h"
#include "socket_watcher.h"
#include "text.h"
#include "x11_errors.h"

namespace openpcomm {

namespace {

App the_app;

/// Return the full path of a file.
CString full_path(const CString& path) {
  TCHAR buffer[MAX_PATH] = _T("");
  LPTSTR name = nullptr;
  const DWORD length = GetFullPathName(path, MAX_PATH, buffer, &name);
  return length > 0 && length < MAX_PATH ? CString(buffer) : path;
}

/// Remove a separator at the end of a folder.
CString without_separator(const CString& path) {
  return path.Right(1) == kPathSeparator ? path.Left(path.GetLength() - 1) : path;
}

/// Return the folder for the documents of the user. A Linux computer can have
/// no such folder. Then the function returns the home folder.
CString documents_folder() {
#ifdef macintosh
  // The classic Mac OS has no users. The first folder is that of the program.
  return full_path(_T("."));
#else
  TCHAR path[MAX_PATH] = _T(".");
  for (const int folder : {CSIDL_PERSONAL, CSIDL_PROFILE}) {
    LPITEMIDLIST item = nullptr;
    if (SUCCEEDED(SHGetSpecialFolderLocation(nullptr, folder, &item))) {
      SHGetPathFromIDList(item, path);
      CoTaskMemFree(item);
      break;
    }
  }
  return without_separator(path);
#endif
}

/// Tell the user why a profile cannot start.
/// @param path    The path of the profile.
/// @param cause   The cause.
/// @param parent  The owner of the message box.
void refuse(const CString& path, const CString& cause, CWnd* parent) {
  parent->MessageBox(path + _T("\n\n") + cause, tr("Start Session"), MB_ICONEXCLAMATION);
}

constexpr TCHAR kCannotRead[] = N_("The program cannot read this file.");

/// Divide the command line at the spaces. Quotes keep a path together.
std::vector<CString> split_arguments(const TCHAR* line) {
  std::vector<CString> out;
  CString word;
  bool quoted = false;
  for (;; ++line) {
    if (*line == _T('"')) {
      quoted = !quoted;
    } else if (*line == _T('\0') || (*line == _T(' ') && !quoted)) {
      if (!word.IsEmpty()) {
        out.push_back(word);
      }
      word.Empty();
      if (*line == _T('\0')) {
        return out;
      }
    } else {
      word += *line;
    }
  }
}

/// Return true if a path ends with an extension. The case has no effect.
bool has_extension(const CString& path, const TCHAR* extension) {
  return path.Right(static_cast<int>(_tcslen(extension))).CompareNoCase(extension) == 0;
}

}  // namespace

App& app() { return the_app; }

BOOL App::InitInstance() {
  ignore_x11_errors();
  watch_sockets();
  SetRegistryKey(_T("OpenPCOMM"));
  use_language(from_window(GetProfileString(_T("Settings"), _T("Language"))));
  folder_ = policies().folder().empty() ? CString(GetProfileString(_T("Settings"), _T("Folder"), documents_folder()))
                                        : without_separator(to_window(policies().folder()));

  std::vector<CString> paths = split_arguments(m_lpCmdLine);
  if (paths.size() == 3 && paths[0] == _T("/measure-paint")) {
    measure_paint(paths[1], paths[2]);
    return FALSE;
  }
  if (paths.size() == 2 && paths[0] == _T("/check-dialogs")) {
    write_file(paths[1], check_dialogs(IDD_MANAGER, IDD_QUICK_CONNECT));
    return FALSE;
  }
  if (paths.size() == 1 && paths[0] == _T("/unregister")) {
    ApiServer::unregister();
    return FALSE;
  }
  // A program that needs the emulator starts it without a window.
  // Windows adds a second option for an automation object.
  const bool quiet = !paths.empty() && paths[0] == _T("/api");
  if (quiet) {
    paths.clear();
  }
  std::vector<std::string> words;
  std::ranges::transform(paths, std::back_inserter(words), from_window);
  LaunchCommand command = LaunchCommand::parse(words);
  for (std::string& path : command.paths) {
    path = from_window(full_path(to_window(path)));
  }
  if (send_to_running_program(command) || command.stop_all || command.stop != 0) {
    return FALSE;
  }
  if (!manager_.create()) {
    return FALSE;
  }
  m_pMainWnd = &manager_;
  programs_.start(quiet);
  launch(command, &manager_);
  if (sessions_.empty() && !quiet) {
    show_manager();
  }
  return TRUE;
}

int App::ExitInstance() {
  HelpWindow::close();
  programs_.stop();
  return CWinApp::ExitInstance();
}

BOOL App::OnIdle(LONG count) {
  if (count <= 0) {
    for (SessionFrame* session : sessions_) {
      session->SendMessageToDescendants(WM_IDLEUPDATECMDUI, TRUE, 0, TRUE, TRUE);
    }
  }
  return CWinApp::OnIdle(count);
}

/// Give the command line to the program that operates already. Then all
/// sessions have different letters.
/// @return False if there is no such program.
bool App::send_to_running_program(const LaunchCommand& command) {
  const HWND window = ::FindWindow(nullptr, ManagerDialog::title());
  if (window == nullptr) {
    return false;
  }
  const CString text = to_window(command.text());
  COPYDATASTRUCT data{};
  data.cbData = static_cast<DWORD>(text.GetLength() * sizeof(TCHAR));
  data.lpData = const_cast<TCHAR*>(static_cast<LPCTSTR>(text));
  ::SendMessage(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data));
  return true;
}

void App::launch(const LaunchCommand& command, CWnd* parent) {
  if (command.stop_all) {
    // The other program must not wait while a session asks the user.
    manager_.PostMessage(WM_COMMAND, ID_APP_EXIT);
    return;
  }
  if (const auto found = std::ranges::find(sessions_, static_cast<TCHAR>(command.stop), &SessionFrame::letter);
      command.stop != 0 && found != sessions_.end()) {
    (*found)->PostMessage(WM_CLOSE);
  }
  StartOptions options{command.letter, command.macro, command.show, true};
  for (const std::string& path : command.paths) {
    start(to_window(path), parent, options);
    options.letter = 0;
  }
  if (!command.view.empty()) {
    use_view(command.view);
  }
}

// ---------------------------------------------------------------------------
// The sessions

/// Return the letter for a new session.
/// @param wanted  The only letter to use, or 0.
/// @return 0 if no letter is free.
TCHAR App::free_letter(TCHAR wanted) const {
  static constexpr TCHAR kLetters[] = _T("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
  static_assert(std::size(kLetters) == kMaxSessions + 1);
  const auto found = std::find_if(kLetters, kLetters + kMaxSessions, [&](TCHAR letter) {
    return (wanted == 0 || letter == wanted) &&
           std::ranges::none_of(sessions_, [&](const SessionFrame* item) { return item->letter() == letter; });
  });
  return *found;
}

/// Make the window of a session.
/// @param path     The profile, or an empty text.
/// @param file     The content of the profile.
/// @param profile  The settings.
/// @param parent   The owner of the message boxes.
/// @param options  How the session starts.
/// @return The session, or nullptr if there is an error.
SessionFrame* App::add_session(const CString& path, const IniFile& file, const Profile& profile, CWnd* parent,
                               const StartOptions& options) {
  const TCHAR letter = free_letter(static_cast<TCHAR>(options.letter));
  if (letter == 0) {
    parent->MessageBox(
        options.letter == 0
            ? tr("52 sessions are active. Close one before you start the next.")
            : tr("The session cannot have the letter %1. A different session has it, or it is not a letter.",
                 static_cast<TCHAR>(options.letter)),
        _T("OpenPCOMM"), MB_ICONEXCLAMATION);
    return nullptr;
  }
  auto* session = new SessionFrame(letter, path, file, profile);
  sessions_.push_back(session);
  if (!session->open(options)) {
    return nullptr;
  }
  sessions_changed();
  return session;
}

ApiResult App::start_for_program(const CString& path, char& letter, ApiShow show) {
  const auto content = read_file(path);
  const IniFile file(content.value_or(""));
  if (!content || !Profile::problem(file).empty() || has_extension(path, _T(".opg"))) {
    return ApiResult::NotFound;
  }
  const TCHAR free = free_letter(static_cast<TCHAR>(letter));
  if (free == 0) {
    return letter == 0 || (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') ? ApiResult::InUse
                                                                                             : ApiResult::BadParameter;
  }
  auto* const session = new SessionFrame(free, path, file, Profile::read(file));
  sessions_.push_back(session);
  if (!session->open_for_program(show)) {
    return ApiResult::Failed;
  }
  letter = static_cast<char>(free);
  sessions_changed();
  return ApiResult::Ok;
}

SessionFrame* App::start(const CString& path, CWnd* parent) { return start(path, parent, {}); }

SessionFrame* App::start(const CString& path, CWnd* parent, const StartOptions& options) {
  const auto content = read_file(path);
  if (!content) {
    refuse(path, tr(kCannotRead), parent);
    return nullptr;
  }
  if (has_extension(path, _T(".bch"))) {
    add_recent(path);
    start_batch(path, *content, parent);
    return sessions_.empty() ? nullptr : sessions_.back();
  }
  const IniFile file(*content);
  if (has_extension(path, _T(".opg"))) {
    add_recent(path);
    SessionFrame* last = nullptr;
    StartOptions member_options = options;
    const auto group = SessionGroup::read(file);
    for (const std::string& member : group.profiles) {
      CString name = to_window(member);
      // A name without a folder is in the folder of the group.
      name = with_folder(name, folder_of(path));
      if (has_extension(name, _T(".opg"))) {
        refuse(path, tr("A group cannot have a different group in it."), parent);
        return nullptr;
      }
      last = start(name, parent, member_options);
      member_options.letter = 0;
    }
    return last;
  }
  if (const std::string problem = Profile::problem(file); !problem.empty()) {
    refuse(path, translated(problem), parent);
    return nullptr;
  }
  add_recent(path);
  return add_session(path, file, Profile::read(file), parent, options);
}

namespace {

/// Start a different program.
/// @param command  The path of the program and its parameters.
/// @param folder   The folder where the program starts.
/// @return False if the program does not start.
bool run_program(const CString& command, const CString& folder) {
#ifdef _WIN32
  STARTUPINFO start{};
  start.cb = sizeof start;
  PROCESS_INFORMATION process{};
  CString line = command;
  const BOOL out = ::CreateProcess(nullptr, line.GetBuffer(0), nullptr, nullptr, FALSE, 0, nullptr,
                                   folder.IsEmpty() ? nullptr : static_cast<LPCTSTR>(folder), &start, &process);
  line.ReleaseBuffer();
  if (out) {
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
  }
  return out != FALSE;
#else
  // The batch files have paths of Windows.
  (void)command;
  (void)folder;
  return false;
#endif
}

}  // namespace

/// Start the sessions and the programs of a batch file.
/// @param path     The path of the file.
/// @param content  The content of the file.
/// @param parent   The owner of the message boxes.
void App::start_batch(const CString& path, const std::string& content, CWnd* parent) {
  const BatchFile batch = BatchFile::parse(content);
  CString programs;
  for (const BatchFile::Item& item : batch.items) {
    programs += item.command.empty() ? CString() : _T("\n") + to_window(item.command);
  }
  const bool run_programs =
      !programs.IsEmpty() &&
      parent->MessageBox(
          tr("The file %1 also starts these programs:\n%2\n\nDo you want to start them?", path, programs),
          _T("OpenPCOMM"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
  for (const BatchFile::Item& item : batch.items) {
    if (!item.command.empty()) {
      if (run_programs && !run_program(to_window(item.command), folder_of(path))) {
        refuse(path, tr("This program does not start: %1", to_window(item.command)), parent);
      }
      continue;
    }
    LaunchCommand command = item.sessions;
    for (std::string& member : command.paths) {
      // The files of a different computer can have a different folder here.
      const CString name = with_folder(to_window(member), folder_of(path));
      const std::size_t last = member.find_last_of("\\/");
      const CString near_batch =
          with_folder(to_window(member.substr(last == std::string::npos ? 0 : last + 1)), folder_of(path));
      member = from_window(read_file(name) ? name : near_batch);
    }
    launch(command, parent);
  }
}

// ---------------------------------------------------------------------------
// The last profiles and the views

std::vector<CString> App::recent() const {
  std::vector<CString> out;
  for (int i = 1; i <= kMaxRecent; ++i) {
    CString key;
    key.Format(_T("Recent%d"), i);
    if (const CString path = const_cast<App*>(this)->GetProfileString(_T("Settings"), key); !path.IsEmpty()) {
      out.push_back(path);
    }
  }
  return out;
}

/// Put a profile at the start of the list of the last profiles.
void App::add_recent(const CString& path) {
  std::vector<CString> all = recent();
  if (!all.empty() && all.front() == path) {
    return;
  }
  std::erase_if(all, [&path](const CString& item) { return item.CompareNoCase(path) == 0; });
  all.insert(all.begin(), path);
  all.resize(std::min<std::size_t>(all.size(), kMaxRecent));
  for (std::size_t i = 0; i < all.size(); ++i) {
    CString key;
    key.Format(_T("Recent%d"), static_cast<int>(i + 1));
    WriteProfileString(_T("Settings"), key, all[i]);
  }
}

/// The name of the file with the views, in the folder of the profiles.
static constexpr TCHAR kViewsFile[] = _T("views.ini");

WindowViews App::views() const {
  return WindowViews::read(IniFile(read_file(with_folder(kViewsFile, folder_)).value_or("")));
}

bool App::save_views(const WindowViews& views) const {
  return write_file(with_folder(kViewsFile, folder_), views.to_file().text());
}

std::vector<WindowState> App::window_states() const {
  std::vector<WindowState> out;
  for (SessionFrame* session : sessions_) {
    if (session->IsWindowVisible()) {
      out.push_back(session->window_state());
    }
  }
  return out;
}

void App::use_view(const std::string& name) const {
  const WindowViews all = views();
  const WindowView* const view = all.find(name);
  if (view == nullptr) {
    return;
  }
  for (const WindowState& state : view->windows) {
    const auto session = std::ranges::find(sessions_, static_cast<TCHAR>(state.letter), &SessionFrame::letter);
    if (session != sessions_.end()) {
      (*session)->use_state(state);
    }
  }
}

std::size_t App::visible_sessions() const {
  return static_cast<std::size_t>(
      std::ranges::count_if(sessions_, [](const SessionFrame* session) { return session->IsWindowVisible() != 0; }));
}

SessionFrame* App::start_printer(const CString& path, const std::string& display_lu, CWnd* parent) {
  const auto content = read_file(path);
  const IniFile file(content.value_or(""));
  Profile profile = Profile::read(file);
  const std::string problem = Profile::problem(file);
  if (!content || !problem.empty() || !is_printer(profile.type)) {
    refuse(path, !content           ? tr(kCannotRead)
                 : !problem.empty() ? translated(problem)
                                    : tr("This profile is not for a printer session."), parent);
    return nullptr;
  }
  const auto active = std::ranges::find_if(sessions_, [&](const SessionFrame* item) {
    return item->path().CompareNoCase(path) == 0 && item->can_print_for(display_lu);
  });
  if (active != sessions_.end()) {
    return *active;
  }
  profile.display_lu = display_lu;
  return add_session(path, file, profile, parent, {.active = false});
}

void App::new_session(CWnd* parent) {
  Profile profile;
  if (SessionDialog(profile, parent).DoModal() == IDOK) {
    copy_session(profile, parent);
  }
}

void App::copy_session(const Profile& profile, CWnd* parent) {
  add_session(CString(), IniFile(), profile, parent, {});
}

void App::open_session(CWnd* parent) {
  CFileDialog dialog(TRUE, _T("ws"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
                     tr("Session profiles and groups (*.ws;*.opg;*.bch)|*.ws;*.opg;*.bch|All files (*.*)|*.*||"),
                     parent);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    start(dialog.GetPathName(), parent);
  }
}

void App::remove_session(SessionFrame* session) {
  std::erase(sessions_, session);
  programs_.service().closed(static_cast<char>(session->letter()));
  // Without a window, the user cannot show the hidden sessions.
  if (const auto hidden = std::ranges::find_if(sessions_, &SessionFrame::hidden_by_user);
      visible_sessions() == 0 && hidden != sessions_.end()) {
    (*hidden)->show();
  }
  sessions_changed();
}

void App::sessions_changed() {
  if (manager_.GetSafeHwnd() == nullptr) {
    return;
  }
  if (sessions_.empty() && !manager_.IsWindowVisible() && !programs_.is_used()) {
    manager_.DestroyWindow();
    PostQuitMessage(0);
    return;
  }
  manager_.refresh();
}

void App::show_manager() {
  manager_.refresh();
  manager_.ShowWindow(SW_SHOWNORMAL);
  manager_.SetForegroundWindow();
}

void App::close_all() {
  // Each session can ask the user. The list changes while the loop operates.
  const std::vector<SessionFrame*> all = sessions_;
  for (SessionFrame* session : all) {
    // A printer session can close with its display session.
    if (is_active(session)) {
      session->SendMessage(WM_CLOSE);
    }
    if (is_active(session)) {
      return;
    }
  }
  if (manager_.GetSafeHwnd() != nullptr) {
    manager_.ShowWindow(SW_HIDE);
    sessions_changed();
  }
}

void App::set_folder(const CString& folder) {
  folder_ = without_separator(folder);
  WriteProfileString(_T("Settings"), _T("Folder"), folder_);
}

/// Make a session with a full screen of text in different colors.
static std::unique_ptr<Session> full_screen_session(const Profile& profile) {
  const int size = profile.screen_size.rows * profile.screen_size.columns;
  if (profile.type == SessionType::DisplayVt) {
    std::string screen = "\x1b[H";
    for (int position = 0; position < size; ++position) {
      if (position % 12 == 0) {
        screen += "\x1b[3" + std::to_string(1 + position / 12 % 7) + "m";
      }
      screen += static_cast<char>('A' + position % 26);
    }
    auto session = std::make_unique<SessionVt>(profile.options_vt());
    session->receive(Bytes(screen.begin(), screen.end()), {});
    return session;
  }
  // Each field has 12 positions.
  Bytes screen{0x7e, 0xc3};
  for (int position = 0; position < size; ++position) {
    if (position % 12 == 0) {
      append(screen, Bytes{0x29, 2, 0xc0, 0x60, 0x42, static_cast<std::uint8_t>(0xf1 + position / 12 % 7)});
    } else {
      screen.push_back(static_cast<std::uint8_t>(0xc1 + position % 9));
    }
  }
  auto session = std::make_unique<Session3270>(profile.options3270());
  session->terminal().receive(screen);
  session->show_terminal();
  return session;
}

/// Measure the paint time of a window with a full screen of text, and write
/// it to a file.
/// @param path    The profile of a 3270 or VT session.
/// @param result  The file to write.
int App::measure_paint(const CString& path, const CString& result) {
  const auto content = read_file(path);
  const Profile profile = Profile::read(IniFile(content.value_or("")));
  const std::unique_ptr<Session> session = full_screen_session(profile);
  CFrameWnd frame;
  TerminalView view;
  frame.Create(nullptr, _T("OpenPCOMM paint test"), WS_OVERLAPPEDWINDOW, CRect(0, 0, 1200, 700));
  view.create(&frame, AFX_IDW_PANE_FIRST);
  frame.ShowWindow(SW_SHOW);
  view.set_appearance(profile.appearance);
  view.set_session(session.get());
  frame.UpdateWindow();
  char text[100];
  std::snprintf(text, sizeof text, "%dx%d full screen: %.2f ms\r\n", profile.screen_size.rows,
                profile.screen_size.columns, view.measure_paint());
  write_file(result, text);
  view.set_session(nullptr);
  frame.DestroyWindow();
  return 0;
}

}  // namespace openpcomm
