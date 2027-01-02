// SPDX-License-Identifier: AGPL-3.0-only
// The window of one session.
#pragma once

#include <afxwin.h>
#include <afxext.h>

#include <memory>

#include "../res/resource.h"
#include "editor.h"
#include "ftp_dialog.h"
#include "macros.h"
#include "openpcomm/connection.h"
#include "openpcomm/idle_limit.h"
#include "openpcomm/launch.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/print_text.h"
#include "openpcomm/profile.h"
#include "openpcomm/response_time.h"
#include "openpcomm/session_service.h"
#include "openpcomm/tls_link.h"
#include "pointer.h"
#include "policies.h"
#include "printing.h"
#include "session_toolbar.h"
#include "terminal_view.h"
#include "transfers.h"
#include "window_controller.h"

namespace openpcomm {

/// How a session starts.
struct StartOptions {
  char letter = 0;    ///< The letter that the session must have, or 0 for the next free one.
  std::string macro{};  ///< The macro that starts at the first connection, or an empty text.
  LaunchShow show = LaunchShow::Window;
  bool active = true;  ///< The keyboard input goes to the new window.
};

/// The frame of a session: the menu, the toolbar, the view and the status
/// bar. It owns the connection.
class SessionFrame : public WithPolicies<CFrameWnd>, public ServiceSession {
 public:
  /// @param letter   The short name of the session.
  /// @param path     The profile, or an empty text for a new session.
  /// @param file     The content of the profile.
  /// @param profile  The settings.
  SessionFrame(TCHAR letter, CString path, IniFile file, Profile profile);

  /// Make and show the window. Connect if the profile asks for it.
  /// @param options  How the window shows, and what starts.
  /// @return False if there is an error. Then the object is deleted.
  bool open(const StartOptions& options = {});

  /// Make and show the window for a program.
  /// @return False if there is an error. Then the object is deleted.
  bool open_for_program(ApiShow show);
  /// Close the window after this message. The user gets no question.
  ApiResult stop_for_program(ApiSave save);

  // The functions of ServiceSession, in session_frame_api.cpp.
  ApiSession describe() const override;
  Session& session() override { return connection_->session(); }
  void flush() override;
  void beep() override;
  ApiResult connect(bool connect) override;
  void limit_idle(std::chrono::minutes time) override { idle_limit_.set(time); }
  ApiResult play(const std::string& name) override;
  ApiResult play_text(const std::string& text) override;
  std::optional<Block> mark() const override { return view_.mark(); }
  ApiResult perform(ApiCommand command) override;
  ApiResult transfer(bool send, const std::string& command, int timeout) override;
  ApiProgress progress() override { return transfers_.progress(); }
  void cancel_transfer() override { transfers_.cancel(); }
  ApiWindow window() override;
  ApiResult set_window(const ApiWindow& window) override;
  ApiResult rename(ApiName name, const std::string& text) override;

  /// Set the function that gets the commands which a program added to the menu.
  void set_program_menu_handler(std::function<void(UINT)> handler) { on_program_menu_ = std::move(handler); }

  /// Return the short name of the session.
  TCHAR letter() const { return letter_; }
  /// Return the path of the profile. It is empty if the user did not save it.
  const CString& path() const { return path_; }
  /// Return one line about the session for the session manager.
  CString summary() const;
  /// Return true if this printer session can print for a display.
  /// @param display_lu  The name of the display.
  bool can_print_for(const std::string& display_lu) const;
  /// Connect the printer session for a display.
  /// @param display_lu  The name of the display, or an empty text.
  void print_for(const std::string& display_lu);
  /// Return the view.
  TerminalView& view() { return view_; }
  /// Return the menu of the window, also if it does not show.
  CMenu& menu() { return window_.menu(); }
  /// Return the place and the font of the window.
  WindowState window_state() { return window_.state(static_cast<char>(letter_)); }
  /// Use the place and the font of a view.
  void use_state(const WindowState& state) { window_.use_state(state); }
  /// Show the window and give it the keyboard input.
  void show();
  /// Hide the window. The session continues.
  void hide();
  /// Return true if the user hid the window, and no program did.
  bool hidden_by_user() const { return hidden_by_user_ && !IsWindowVisible(); }
  /// Save the profile. Ask for a name if it has none.
  /// @return False if the user stops, or if there is an error.
  bool save();

 protected:
  BOOL PreCreateWindow(CREATESTRUCT& create) override;
  void PostNcDestroy() override { delete this; }
  /// Return the text for a command. Without a command, show the state of the
  /// connection.
  void GetMessageString(UINT id, CString& text) const override;
  void OnUpdateFrameTitle(BOOL) override { update_title(); }
  afx_msg int OnCreate(LPCREATESTRUCT create);
  afx_msg void OnDestroy();
  afx_msg void OnClose();
  afx_msg void OnTimer(UINT_PTR id);
  afx_msg void OnSetFocus(CWnd* old);
  afx_msg LRESULT OnNetwork(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnTransferRequest(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnCertificate(WPARAM wparam, LPARAM lparam);
  afx_msg void OnFileClose() { PostMessage(WM_CLOSE); }
  afx_msg void OnNew();
  afx_msg void OnOpen();
  afx_msg void OnSave() { save(); }
  afx_msg void OnSaveAs() { save_as(); }
  afx_msg void OnManager();
  afx_msg void OnLanguage();
  afx_msg void OnFont();
  afx_msg void OnColors();
  afx_msg void OnCursor();
  afx_msg void OnTrace();
  afx_msg void OnConfigure();
  afx_msg void OnInitMenuPopup(CMenu* menu, UINT index, BOOL system);
  afx_msg void OnRunSame();
  afx_msg void OnPrintScreen() { printing_.print_screen(connection_->session().screen()); }
  afx_msg void OnPrintPicture() { printing_.print_picture(); }
  afx_msg void OnPrintCollect() { printing_.collect(connection_->session().screen()); }
  afx_msg void OnPrintCollection() { printing_.print_collection(); }
  afx_msg void OnPrintClearCollection() { printing_.clear_collection(); }
  afx_msg void OnUpdatePrintCollection(CCmdUI* command) { command->Enable(printing_.collected() > 0); }
  afx_msg void OnPrintSetup() { printing_.printer_setup(); }
  afx_msg void OnPrintPageSetup() { printing_.page_setup(); }
  afx_msg void OnPrintPictureSetup() { printing_.picture_setup(); }
  afx_msg void OnTransfer(UINT id) { transfers_.transfer(id == ID_TRANSFER_SEND); }
  afx_msg void OnUpdateTransfer(CCmdUI* command) { command->Enable(transfers_.available()); }
  afx_msg void OnUpdateTransferSettings(CCmdUI* command) { command->Enable(transfers_.has_settings()); }
  afx_msg void OnUpdateTransferTypes(CCmdUI* command) { command->Enable(transfers_.has_types()); }
  afx_msg void OnTransferStatus() { transfers_.show_status(); }
  afx_msg void OnUpdateTransferStatus(CCmdUI* command) { command->Enable(transfers_.has_status()); }
  afx_msg void OnTransferFtp() { ftp_.show(this, folder()); }
  afx_msg void OnTransferTypes() { transfers_.types_setup(); }
  afx_msg void OnTransferSettings() { transfers_.settings_setup(); }
  afx_msg void OnTransferTable() { transfers_.table_setup(); }
  afx_msg void OnTransferHost(UINT id);
  afx_msg void OnUpdateTransferHost(CCmdUI* command);
  afx_msg void OnEdit(UINT id);
  afx_msg void OnUpdateEdit(CCmdUI* command);
  afx_msg void OnEditOptions();
  afx_msg void OnMacro(UINT id);
  afx_msg void OnUpdateMacro(CCmdUI* command);
  afx_msg LRESULT OnMacroQuestion(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnScriptCall(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnStartPrinter(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnScriptEnded(WPARAM wparam, LPARAM lparam);
  afx_msg LRESULT OnProgramRequest(WPARAM work, LPARAM);
  afx_msg void OnPermitPrograms() { profile_.permits_programs = !profile_.permits_programs; }
  afx_msg void OnUpdatePermitPrograms(CCmdUI* command) { command->SetCheck(profile_.permits_programs); }
  afx_msg void OnSaveOnExit() { profile_.save_on_exit = !profile_.save_on_exit; }
  afx_msg void OnUpdateSaveOnExit(CCmdUI* command) { command->SetCheck(profile_.save_on_exit); }
  afx_msg void OnProgramMenu(UINT id);
  afx_msg void OnUpdateProgramMenu(CCmdUI* command);
  afx_msg void OnActionNow();
  afx_msg void OnShowKeypad() { pointer_.toggle_keypad(); }
  afx_msg void OnUpdateShowKeypad(CCmdUI* command) { command->SetCheck(pointer_.has_keypad()); }
  afx_msg void OnKeypadSetup() { pointer_.keypad_setup(); }
  afx_msg void OnHotspotsSetup() { pointer_.hotspots_setup(); }
  afx_msg void OnMouseSetup() { pointer_.mouse_setup(); }
  afx_msg void OnToolbarSetup() { toolbar_.setup(); }
  afx_msg void OnToolbarStyle() { toolbar_.style(); }
  afx_msg void OnToolbarLoad() { toolbar_.load(); }
  afx_msg void OnToolbarSave() { toolbar_.save(); }
  afx_msg void OnToolbarAction(UINT id);
  afx_msg BOOL OnToolbarTip(UINT id, NMHDR* header, LRESULT* result);
  afx_msg void OnClipboard();
  afx_msg void OnToggleConnection();
  afx_msg void OnUpdateToggleConnection(CCmdUI* command);
  afx_msg void OnAutoConnect();
  afx_msg void OnUpdateAutoConnect(CCmdUI* command);
  afx_msg void OnJump(UINT id);
  afx_msg void OnShowHidden(UINT id);
  afx_msg void OnUseView(UINT id);
  afx_msg void OnRecent(UINT id);
  afx_msg void OnHide() { hide(); }
  afx_msg void OnUpdateHide(CCmdUI* command);
  afx_msg void OnViewsSetup();
  afx_msg void OnWindowSetup();
  afx_msg void OnQuickConnect();
  afx_msg void OnMenuBar() { window_.toggle_menu_bar(); }
  afx_msg void OnUpdateMenuBar(CCmdUI* command) { command->SetCheck(profile_.appearance.menu_bar); }
  afx_msg void OnFullScreen() { window_.toggle_full_screen(); }
  afx_msg void OnUpdateFullScreen(CCmdUI* command) { command->SetCheck(window_.full_screen()); }
  afx_msg void OnSysCommand(UINT id, LPARAM lparam);
  afx_msg void OnContextMenu(CWnd* window, CPoint point);
  afx_msg void OnHelpIndex();
  afx_msg void OnHelpKeys();
  afx_msg void OnHelpTopic(UINT id);
  afx_msg void OnKeyboardSetup();
  afx_msg void OnSecurity();
  afx_msg void OnSnaStatus();
  afx_msg void OnMenuKey(UINT id);
  afx_msg void OnAbout();
  DECLARE_MESSAGE_MAP()

 private:
  /// What a program wants after it got its answer.
  enum ProgramWork : WPARAM { kConnect, kPlay, kSaveAndStop, kStop };
  static constexpr UINT kProgramMessage = WM_APP + 12;

  bool make_window();
  bool take_click(const MouseClick& click, int position);
  void make_connection();
  void OnConnect();
  void OnDisconnect();
  void show_keys_menu();
  void use_keyboard();
  CString folder() const;
  void perform(const Action& action);
  void record(const Action& action);
  void show_help(std::string_view name);
  /// Use the colors that the user selected in Windows.
  afx_msg void OnSysColorChange();
  afx_msg void OnSettingChange(UINT what, LPCTSTR section);
  void run();
  bool print_host_data(bool end);
  void update_title();
  void update_status();
  void update_security();
  int status_text_width(const CString& text);
  void show_response_time();
  void measure_response();
  std::string kerberos_ticket_of_host();
  bool ask_passwords();
  void edit_appearance(CDialog&& dialog);
  void use_link_settings(const Profile& changed);
  bool save_as();

  TCHAR letter_;
  CString path_;
  IniFile file_;
  Profile saved_;    ///< The settings in the file.
  Profile profile_;  ///< The settings now.
  std::unique_ptr<Connection> connection_;
  TlsLink* tls_ = nullptr;  ///< The secure link, which connection_ owns, or nullptr.
  PrintJob print_job_;
  PrinterStart printer_start_;
  std::string display_name_;  ///< The name of this display for its printer session.
  SessionFrame* printer_ = nullptr;  ///< The printer session. It can be closed already.
  TerminalView view_;
  Editor editor_;
  MacroController macros_;
  PointerController pointer_;
  PrintController printing_;
  TransferController transfers_;
  FtpDialog ftp_;
  ResponseTime response_time_;
  IdleLimit idle_limit_;
  KeyboardMap keyboard_;  ///< The functions of the keys now.
  ToolbarController toolbar_;
  CStatusBar status_bar_;
  WindowController window_;
  HMENU assist_menu_ = nullptr;
  CString title_;
  CString program_title_;      ///< The name that a program gave to the window.
  std::function<void(UINT)> on_program_menu_;
  std::string first_macro_;    ///< The macro for the first connection, from the command line.
  std::string program_macro_;  ///< The macro that a program wants to play.
  CString status_;
  CString security_;
  CString sign_on_error_;  ///< The cause if Windows gave no Kerberos ticket.
  bool certificate_asked_ = false;  ///< The user decided about the certificate.
  bool macro_asked_ = false;  ///< The dialog for the input of a macro opens or shows.
  bool running_ = false;
  bool hidden_by_user_ = false;
};

}  // namespace openpcomm
