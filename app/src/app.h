// SPDX-License-Identifier: AGPL-3.0-only
// The program object. It owns the list of the sessions.
#pragma once

#include <afxwin.h>

#include <vector>

#include "manager_dialog.h"

namespace openpcomm {

struct Profile;
class IniFile;
class SessionFrame;

/// The program. All sessions are in one process.
class App : public CWinApp {
 public:
  /// The largest number of sessions. Each has a letter: A to Z and a to z.
  static constexpr std::size_t kMaxSessions = 52;

  BOOL InitInstance() override;
  /// Set the state of the toolbar buttons of all sessions. MFC does this
  /// only for the main window, which is the session manager.
  BOOL OnIdle(LONG count) override;

  /// Start the sessions of a profile or of a group.
  /// @param path    The path of a .ws or .opg file.
  /// @param parent  The owner of the message boxes.
  /// @return The last session that started, or nullptr.
  SessionFrame* start(const CString& path, CWnd* parent);
  /// Ask for the parameters of a new session and start it.
  void new_session(CWnd* parent);
  /// Start a session with the settings of a different one.
  /// @param profile  The settings. The new session has no file.
  /// @param parent   The owner of the message boxes.
  void copy_session(const Profile& profile, CWnd* parent);
  /// Ask for a profile and start it.
  void open_session(CWnd* parent);
  /// Show the session manager.
  void show_manager();
  /// Close all sessions. The user can stop this.
  void close_all();

  /// Return the active sessions, in the order of their start.
  const std::vector<SessionFrame*>& sessions() const { return sessions_; }
  /// Remove a session that closes.
  void remove_session(SessionFrame* session);
  /// Show a change of the sessions in the session manager. Stop the program
  /// if it has no more windows.
  void sessions_changed();

  /// Return the folder that has the profiles.
  CString folder() const { return folder_; }
  /// Set the folder that has the profiles.
  void set_folder(const CString& folder);

 private:
  SessionFrame* add_session(const CString& path, const IniFile& file, const Profile& profile, CWnd* parent);
  bool send_to_running_program(const std::vector<CString>& paths);
  int measure_paint(const CString& path, const CString& result);

  ManagerDialog manager_;
  std::vector<SessionFrame*> sessions_;
  CString folder_;
};

/// Return the program object.
App& app();

}  // namespace openpcomm
