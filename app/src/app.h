// SPDX-License-Identifier: AGPL-3.0-only
// The program object. It owns the list of the sessions.
#pragma once

#include <afxwin.h>

#include <algorithm>
#include <string>
#include <vector>

#include "api_server.h"
#include "manager_dialog.h"
#include "openpcomm/sna_nodes.h"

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
  int ExitInstance() override;
  BOOL OnIdle(LONG count) override;

  /// Start the sessions of a profile or of a group.
  /// @param path    The path of a .ws or .opg file.
  /// @param parent  The owner of the message boxes.
  /// @return The last session that started, or nullptr.
  SessionFrame* start(const CString& path, CWnd* parent);
  /// Start the printer session of a display session, or use the one that is
  /// active already.
  /// @param path        The profile of the printer session.
  /// @param display_lu  The name of the display, or an empty text.
  /// @param parent      The owner of the message boxes.
  /// @return The printer session, or nullptr if there is an error.
  SessionFrame* start_printer(const CString& path, const std::string& display_lu, CWnd* parent);
  /// Return true if a session is active.
  bool is_active(const SessionFrame* session) const { return std::ranges::count(sessions_, session) > 0; }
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

  /// Start a session for a program. No message box shows.
  /// @param path    The profile.
  /// @param letter  The letter, or 0 for the next free one. It gets the letter
  ///                of the new session.
  ApiResult start_for_program(const CString& path, char& letter, ApiShow show);
  /// Return the part that answers other programs.
  ApiServer& programs() { return programs_; }
  ManagerDialog& manager() { return manager_; }
  /// Return the SNA nodes that the sessions share.
  sna::NodeTable& nodes() { return nodes_; }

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
  SessionFrame* add_session(const CString& path, const IniFile& file, const Profile& profile, CWnd* parent, bool active = true);
  TCHAR free_letter(TCHAR wanted = 0) const;
  bool send_to_running_program(const std::vector<CString>& paths);
  int measure_paint(const CString& path, const CString& result);

  ManagerDialog manager_;
  sna::NodeTable nodes_;
  ApiServer programs_;
  std::vector<SessionFrame*> sessions_;
  CString folder_;
};

/// Return the program object.
App& app();

}  // namespace openpcomm
