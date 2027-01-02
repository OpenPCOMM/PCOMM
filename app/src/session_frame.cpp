// SPDX-License-Identifier: AGPL-3.0-only
#include "session_frame.h"

#include <afxdlgs.h>
#include <shellapi.h>

#include <algorithm>
#include <utility>

#include "../res/resource.h"
#include "app.h"
#include "dialogs.h"
#include "help.h"
#include "keyboard_dialogs.h"
#include "language.h"
#include "macro_dialogs.h"
#include "openpcomm/kerberos.h"
#include "openpcomm/session_factory.h"
#include "openpcomm/tcp_link.h"
#include "security_dialogs.h"
#include "sna_dialogs.h"
#include "text.h"
#include "window_dialogs.h"

namespace openpcomm {

namespace {

constexpr UINT kNetworkMessage = WM_APP + 1;
constexpr UINT kCertificateMessage = WM_APP + 2;
constexpr UINT kMacroMessage = WM_APP + 3;
constexpr UINT kPrinterMessage = WM_APP + 4;
constexpr UINT kTransferMessage = WM_APP + 5;
constexpr UINT_PTR kRunTimer = 1;
// The network sends messages, thus the timer is only for the time-outs.
constexpr UINT kRunTime = 100;
constexpr UINT kShortRunTime = 20;

/// The functions of the Host Keys menu, from ID_KEY_FIRST.
constexpr Key kMenuKeys[] = {
    Key::Enter, Key::Clear,           Key::Reset,      Key::Attention, Key::SysReq,    Key::Pa1,         Key::Pa2,
    Key::Pa3,   Key::EraseEndOfField, Key::EraseInput, Key::Duplicate, Key::FieldMark, Key::CursorSelect,
    Key::FieldExit, Key::FieldPlus,    Key::FieldMinus, Key::Help,      Key::Print,     Key::RollUp,      Key::RollDown,
    Key::TestRequest,
    // The keys of a VT display.
    Key::Escape, Key::HoldScreen, Key::Break, Key::Compose, Key::Answerback, Key::Find, Key::Insert, Key::Delete,
    Key::Select, Key::PreviousScreen, Key::NextScreen, Key::KeypadPf1, Key::KeypadPf2, Key::KeypadPf3, Key::KeypadPf4,
    Key::F15, Key::F16, Key::EditMode, Key::EraseInput, Key::KeypadEnter};
static_assert(std::size(kMenuKeys) == ID_KEY_LAST - ID_KEY_FIRST + 1);

/// The commands of the menu Edit, from ID_BLOCK_FIRST.
constexpr Command kEditCommands[] = {Command::Undo,      Command::Cut,       Command::Copy,   Command::CopyAppend,
                                     Command::Paste,     Command::PasteNext, Command::ClearText, Command::CopyLink,
                                     Command::Unmark,    Command::SelectAll};
static_assert(std::size(kEditCommands) == ID_BLOCK_LAST - ID_BLOCK_FIRST + 1);

}  // namespace

BEGIN_MESSAGE_MAP(SessionFrame, CFrameWnd)
  ON_WM_CREATE()
  ON_WM_DESTROY()
  ON_WM_CLOSE()
  ON_WM_TIMER()
  ON_WM_SETFOCUS()
  ON_WM_INITMENUPOPUP()
  ON_MESSAGE(kNetworkMessage, OnNetwork)
  ON_MESSAGE(kCertificateMessage, OnCertificate)
  ON_MESSAGE(kMacroMessage, OnMacroQuestion)
  ON_MESSAGE(kTransferMessage, OnTransferRequest)
  ON_MESSAGE(kPrinterMessage, OnStartPrinter)
  ON_MESSAGE(MacroController::kCallMessage, OnScriptCall)
  ON_MESSAGE(MacroController::kEndedMessage, OnScriptEnded)
  ON_COMMAND(ID_FILE_CLOSE, OnFileClose)
  ON_COMMAND(ID_SESSION_NEW, OnNew)
  ON_COMMAND(ID_SESSION_OPEN, OnOpen)
  ON_COMMAND(ID_SESSION_SAVE, OnSave)
  ON_COMMAND(ID_SESSION_SAVE_AS, OnSaveAs)
  ON_COMMAND(ID_SESSION_MANAGER, OnManager)
  ON_COMMAND(ID_SESSION_SAME, OnRunSame)
  ON_COMMAND(ID_SCREEN_PRINT, OnPrintScreen)
  ON_COMMAND(ID_PRINT_PICTURE, OnPrintPicture)
  ON_COMMAND(ID_PRINT_COLLECT, OnPrintCollect)
  ON_COMMAND(ID_PRINT_COLLECTION, OnPrintCollection)
  ON_COMMAND(ID_PRINT_CLEAR_COLLECTION, OnPrintClearCollection)
  ON_UPDATE_COMMAND_UI(ID_PRINT_COLLECTION, OnUpdatePrintCollection)
  ON_UPDATE_COMMAND_UI(ID_PRINT_CLEAR_COLLECTION, OnUpdatePrintCollection)
  ON_COMMAND(ID_PRINT_SETUP, OnPrintSetup)
  ON_COMMAND(ID_PRINT_PAGE_SETUP, OnPrintPageSetup)
  ON_COMMAND(ID_PRINT_PICTURE_SETUP, OnPrintPictureSetup)
  ON_COMMAND_RANGE(ID_TRANSFER_SEND, ID_TRANSFER_RECEIVE, OnTransfer)
  ON_UPDATE_COMMAND_UI_RANGE(ID_TRANSFER_SEND, ID_TRANSFER_RECEIVE, OnUpdateTransfer)
  ON_COMMAND(ID_TRANSFER_STATUS, OnTransferStatus)
  ON_UPDATE_COMMAND_UI(ID_TRANSFER_STATUS, OnUpdateTransferStatus)
  ON_COMMAND(ID_TRANSFER_FTP, OnTransferFtp)
  ON_COMMAND(ID_TRANSFER_TYPES, OnTransferTypes)
  ON_COMMAND(ID_TRANSFER_SETTINGS, OnTransferSettings)
  ON_COMMAND(ID_TRANSFER_TABLE, OnTransferTable)
  ON_UPDATE_COMMAND_UI(ID_TRANSFER_SETTINGS, OnUpdateTransferSettings)
  ON_UPDATE_COMMAND_UI(ID_TRANSFER_TYPES, OnUpdateTransferTypes)
  ON_UPDATE_COMMAND_UI(ID_TRANSFER_TABLE, OnUpdateTransferTypes)
  ON_COMMAND_RANGE(ID_TRANSFER_TSO, ID_TRANSFER_CICS, OnTransferHost)
  ON_UPDATE_COMMAND_UI_RANGE(ID_TRANSFER_TSO, ID_TRANSFER_CICS, OnUpdateTransferHost)
  ON_COMMAND_RANGE(ID_BLOCK_FIRST, ID_BLOCK_LAST, OnEdit)
  ON_UPDATE_COMMAND_UI_RANGE(ID_BLOCK_FIRST, ID_BLOCK_LAST, OnUpdateEdit)
  ON_COMMAND(ID_EDIT_OPTIONS, OnEditOptions)
  ON_COMMAND_RANGE(ID_MACRO_FIRST, ID_MACRO_LAST, OnMacro)
  ON_UPDATE_COMMAND_UI_RANGE(ID_MACRO_FIRST, ID_MACRO_LAST, OnUpdateMacro)
  ON_COMMAND(ID_ACTION_NOW, OnActionNow)
  ON_COMMAND(ID_KEYPAD_SHOW, OnShowKeypad)
  ON_UPDATE_COMMAND_UI(ID_KEYPAD_SHOW, OnUpdateShowKeypad)
  ON_COMMAND(ID_KEYPAD_SETUP, OnKeypadSetup)
  ON_COMMAND(ID_HOTSPOTS_SETUP, OnHotspotsSetup)
  ON_COMMAND(ID_MOUSE_SETUP, OnMouseSetup)
  ON_COMMAND(ID_TOOLBAR_SETUP, OnToolbarSetup)
  ON_COMMAND(ID_TOOLBAR_STYLE, OnToolbarStyle)
  ON_COMMAND(ID_TOOLBAR_LOAD, OnToolbarLoad)
  ON_COMMAND(ID_TOOLBAR_SAVE, OnToolbarSave)
  ON_COMMAND_RANGE(ID_TOOLBAR_ACTION_FIRST, ID_TOOLBAR_ACTION_LAST, OnToolbarAction)
  ON_NOTIFY_EX_RANGE(TTN_NEEDTEXT, 0, 0xFFFF, OnToolbarTip)
  ON_COMMAND(ID_CLIPBOARD_VIEW, OnClipboard)
  ON_COMMAND(ID_VIEW_FONT, OnFont)
  ON_COMMAND(ID_VIEW_LANGUAGE, OnLanguage)
  ON_COMMAND(ID_VIEW_COLORS, OnColors)
  ON_COMMAND(ID_VIEW_CURSOR, OnCursor)
  ON_COMMAND(ID_VIEW_TRACE, OnTrace)
  ON_COMMAND(ID_LINK_CONFIGURE, OnConfigure)
  ON_COMMAND(ID_LINK_TOGGLE, OnToggleConnection)
  ON_UPDATE_COMMAND_UI(ID_LINK_TOGGLE, OnUpdateToggleConnection)
  ON_COMMAND(ID_LINK_AUTO_CONNECT, OnAutoConnect)
  ON_UPDATE_COMMAND_UI(ID_LINK_AUTO_CONNECT, OnUpdateAutoConnect)
  ON_COMMAND_RANGE(ID_WINDOW_FIRST, ID_WINDOW_LAST, OnJump)
  ON_COMMAND_RANGE(ID_WINDOW_SHOW_FIRST, ID_WINDOW_SHOW_LAST, OnShowHidden)
  ON_COMMAND_RANGE(ID_VIEWS_FIRST, ID_VIEWS_LAST, OnUseView)
  ON_COMMAND_RANGE(ID_RECENT_FIRST, ID_RECENT_LAST, OnRecent)
  ON_COMMAND(ID_WINDOW_HIDE, OnHide)
  ON_UPDATE_COMMAND_UI(ID_WINDOW_HIDE, OnUpdateHide)
  ON_COMMAND(ID_VIEWS_SETUP, OnViewsSetup)
  ON_COMMAND(ID_VIEW_WINDOW_SETUP, OnWindowSetup)
  ON_COMMAND(ID_LINK_QUICK, OnQuickConnect)
  ON_COMMAND(ID_VIEW_MENU_BAR, OnMenuBar)
  ON_UPDATE_COMMAND_UI(ID_VIEW_MENU_BAR, OnUpdateMenuBar)
  ON_COMMAND(ID_VIEW_FULL_SCREEN, OnFullScreen)
  ON_UPDATE_COMMAND_UI(ID_VIEW_FULL_SCREEN, OnUpdateFullScreen)
  ON_WM_SYSCOMMAND()
  ON_WM_CONTEXTMENU()
  ON_COMMAND(ID_HELP_INDEX, OnHelpIndex)
  ON_COMMAND(ID_HELP_KEYS, OnHelpKeys)
  ON_WM_SYSCOLORCHANGE()
  ON_WM_SETTINGCHANGE()
  ON_COMMAND_RANGE(ID_HELP_PAGE_COMMANDS, ID_HELP_PAGE_USING, OnHelpTopic)
  ON_COMMAND(ID_KEYBOARD_SETUP, OnKeyboardSetup)
  ON_COMMAND(ID_LINK_SECURITY, OnSecurity)
  ON_COMMAND(ID_LINK_SNA_STATUS, OnSnaStatus)
  ON_COMMAND_RANGE(ID_KEY_FIRST, ID_KEY_LAST, OnMenuKey)
  ON_COMMAND(ID_APP_ABOUT, OnAbout)
  ON_COMMAND(ID_PERMIT_PROGRAMS, OnPermitPrograms)
  ON_UPDATE_COMMAND_UI(ID_PERMIT_PROGRAMS, OnUpdatePermitPrograms)
  ON_COMMAND(ID_SAVE_ON_EXIT, OnSaveOnExit)
  ON_UPDATE_COMMAND_UI(ID_SAVE_ON_EXIT, OnUpdateSaveOnExit)
  ON_MESSAGE(kProgramMessage, OnProgramRequest)
  ON_COMMAND_RANGE(ID_PROGRAM_MENU_FIRST, ID_PROGRAM_MENU_LAST, OnProgramMenu)
  ON_UPDATE_COMMAND_UI_RANGE(ID_PROGRAM_MENU_FIRST, ID_PROGRAM_MENU_LAST, OnUpdateProgramMenu)
END_MESSAGE_MAP()

SessionFrame::SessionFrame(TCHAR letter, CString path, IniFile file, Profile profile)
    : letter_(letter),
      path_(std::move(path)),
      file_(std::move(file)),
      saved_(policies().enforce(Profile::read(file_))),
      profile_(policies().enforce(profile)),
      editor_(*this, view_, std::string("Session") + static_cast<char>(letter)),
      macros_(*this, view_, profile_, static_cast<char>(letter)),
      pointer_(*this, view_, profile_),
      printing_(*this, view_, profile_),
      transfers_(*this, profile_, kNetworkMessage),
      ftp_(profile_),
      toolbar_(*this, profile_),
      window_(*this, view_, toolbar_, status_bar_, profile_) {}

/// Make the window in its place. It does not show.
/// @return False if there is an error. Then the object is deleted.
bool SessionFrame::make_window() {
  if (!LoadFrame(IDR_SESSION, WS_OVERLAPPEDWINDOW)) {
    return false;
  }
  translate_menu(*GetMenu());
  window_.attach();
  make_connection();
  const Appearance& look = profile_.appearance;
  window_.use_settings();
  const CRect place(CPoint(look.window[0], look.window[1]), CSize(look.window[2], look.window[3]));
  // The display can be smaller than at the time of the last start.
  const CRect display(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
  CRect visible;
  if (place.Width() > 0 && visible.IntersectRect(&place, &display)) {
    MoveWindow(&place);
  } else {
    window_.fit();
  }
  return true;
}

bool SessionFrame::open(const StartOptions& options) {
  if (!make_window()) {
    return false;
  }
  first_macro_ = options.macro;
  if (options.show == LaunchShow::Icon) {
    ShowWindow(SW_SHOWMINNOACTIVE);
  } else if (options.show == LaunchShow::Window) {
    ShowWindow(options.active ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE);
    if (profile_.appearance.full_screen) {
      window_.toggle_full_screen();
    }
    UpdateWindow();
  }
  if (profile_.auto_connect && !profile_.host_name().empty()) {
    OnConnect();
  }
  update_status();
  return true;
}

BOOL SessionFrame::PreCreateWindow(CREATESTRUCT& create) {
  create.dwExStyle &= ~static_cast<DWORD>(WS_EX_CLIENTEDGE);
  return CFrameWnd::PreCreateWindow(create);
}

/// Return the width of a text in the status bar.
int SessionFrame::status_text_width(const CString& text) {
  CClientDC dc(&status_bar_);
  CFont* const old = dc.SelectObject(status_bar_.GetFont());
  const int out = dc.GetTextExtent(text).cx;
  dc.SelectObject(old);
  return out;
}

int SessionFrame::OnCreate(LPCREATESTRUCT create) {
  toolbar_.set_folder([this] { return folder(); });
  static constexpr UINT kPanes[] = {ID_SEPARATOR, ID_INDICATOR_RESPONSE, ID_INDICATOR_SECURITY};
  if (CFrameWnd::OnCreate(create) == -1 || !view_.create(this, AFX_IDW_PANE_FIRST) ||
      !toolbar_.use_settings() || !status_bar_.Create(this) ||
      !status_bar_.SetIndicators(kPanes, std::size(kPanes))) {
    return -1;
  }
  if (program_charset() != DEFAULT_CHARSET) {
    status_bar_.SetFont(&program_font());
  }
  // The text in the resources is only for the width in English.
  const int security = status_bar_.CommandToIndex(ID_INDICATOR_SECURITY);
  status_bar_.SetPaneInfo(security, ID_INDICATOR_SECURITY, SBPS_NORMAL,
                          status_text_width(tr("%1, not verified", _T("TLSv1.3"))));
  status_bar_.SetPaneText(security, _T(""));
  show_response_time();
  view_.set_input_handler([this] { run(); });
  view_.set_action_handler([this](const Action& action) { perform(action); });
  view_.set_command_listener([this](const Action& action) { record(action); });
  view_.set_mark_handler([this] { editor_.marked(); });
  view_.set_click_filter([this](const MouseClick& click, int position) { return take_click(click, position); });
  editor_.set_change_handler([this] {
    run();
    view_.refresh();
  });
  window_.set_folder([this] { return folder(); });
  macros_.set_folder([this] { return folder(); });
  pointer_.set_folder([this] { return folder(); });
  printing_.set_folder([this] { return folder(); });
  transfers_.set_folder([this] { return folder(); });
  printing_.set_title([this] { return title_; });
  view_.set_key_filter([this](std::uint32_t code) { return app().programs().service().take_key(*this, code); });
  view_.set_alarm_handler([this] { app().programs().service().alarm(*this); });
  pointer_.set_text_handler([this](const CString& text) { SetMessageText(text); });
  macros_.set_change_handler([this] {
    view_.refresh();
    update_status();
  });
  SetTimer(kRunTimer, kRunTime, nullptr);
  return 0;
}

/// Make a new connection from the settings. The old one ends.
void SessionFrame::make_connection() {
  print_host_data(true);
  editor_.set_session(nullptr);
  macros_.set_session(nullptr);
  pointer_.set_session(nullptr);
  transfers_.set_session(nullptr);
  view_.set_session(nullptr);
  // The user can change the settings in a dialog.
  profile_ = policies().enforce(profile_);
  std::unique_ptr<Link> link;
  if (profile_.sna.active()) {
    link = app().nodes().make_link(profile_);
  } else {
    link = std::make_unique<TcpLink>(profile_.host, profile_.port);
  }
  tls_ = nullptr;
  if (profile_.tls.secure() && !profile_.sna.active()) {
    auto secure = std::make_unique<TlsLink>(std::move(link), profile_.tls, profile_.host);
    tls_ = secure.get();
    link = std::move(secure);
  }
  link->set_window(m_hWnd, kNetworkMessage);
  // No message tells that SNA data arrived on Ethernet, or that it is for
  // this session and not for a different one of the node.
  SetTimer(kRunTimer, profile_.sna.active() ? kShortRunTime : kRunTime, nullptr);
  Profile profile = profile_;
  profile.sign_on.ticket = [this] { return kerberos_ticket_of_host(); };
  if (const auto printer = read_file(with_folder(to_window(profile_.printer_link.file), folder()));
      printer && !profile_.printer_link.file.empty()) {
    profile.use_printer(Profile::read(IniFile(*printer)));
  }
  profile.vt.find_transfers = profile_.transfer.modem.ask && !policies().locks(Lock::Transfer);
  auto session = make_session(profile);
  session->set_keep_alive(profile_.keep_alive);
  connection_ = std::make_unique<Connection>(std::move(link), std::move(session), profile_.auto_reconnect);
  view_.set_appearance(profile_.appearance);
  view_.set_session(&connection_->session(), profile_.type == SessionType::DisplayVt ? 0 : profile_.code_page);
  editor_.set_settings(profile_.edit);
  editor_.set_session(&connection_->session());
  macros_.set_session(&connection_->session());
  pointer_.set_session(&connection_->session());
  transfers_.set_session(&connection_->session());
  app().programs().service().attach(*this);
  response_time_ = {};
  pointer_.use_settings();
  use_keyboard();
  update_title();
  update_status();
}

/// Return the folder for files without a path: the one of the profile.
CString SessionFrame::folder() const {
  const CString own = folder_of(path_);
  return own.IsEmpty() ? app().folder() : own;
}

/// Use the keys that the settings select.
void SessionFrame::use_keyboard() {
  CString error;
  keyboard_ = load_keyboard(profile_, folder(), error);
  view_.set_keyboard(keyboard_);
  show_keys_menu();
  if (!error.IsEmpty()) {
    MessageBox(error, tr("Keyboard Setup"), MB_ICONEXCLAMATION);
  }
}

void SessionFrame::OnKeyboardSetup() {
  if (KeyboardDialog(profile_, folder(), this).DoModal() == IDOK) {
    use_keyboard();
  }
}

/// Do a command of the keyboard.
void SessionFrame::perform(const Action& action) {
  const auto* command = std::get_if<Command>(&action);
  if (command != nullptr && policies().locks(lock_of(*command))) {
    return;
  }
  if (const auto* macro = std::get_if<RunMacro>(&action)) {
    macros_.play(macro->name);
    return;
  }
  if (command == nullptr || editor_.perform(*command)) {
    return;
  }
  Appearance& look = profile_.appearance;
  /// Return the value after a value, or the first one.
  const auto after = [](auto value, int count) {
    return static_cast<decltype(value)>((static_cast<int>(value) + 1) % count);
  };
  switch (*command) {
    case Command::PrintScreen: OnPrintScreen(); return;
    case Command::RecordMacro: macros_.perform(macros_.can(MacroCommand::Record) ? MacroCommand::Record : MacroCommand::Stop); return;
    case Command::PauseMacro: macros_.perform(MacroCommand::Pause); return;
    case Command::PlayMacro: macros_.perform(MacroCommand::Play); return;
    case Command::StopMacro: macros_.perform(MacroCommand::Quit); return;
    case Command::NextSession: {
      // A hidden window does not get the keyboard input.
      const auto& sessions = app().sessions();
      const std::size_t here = static_cast<std::size_t>(std::ranges::find(sessions, this) - sessions.begin());
      for (std::size_t i = 1; i < sessions.size(); ++i) {
        if (SessionFrame* const next = sessions[(here + i) % sessions.size()]; next->IsWindowVisible()) {
          next->ActivateFrame();
          break;
        }
      }
      return;
    }
    case Command::ShowKeypad: pointer_.toggle_keypad(); return;
    case Command::FullScreen: window_.toggle_full_screen(); return;
    case Command::MenuBar: window_.toggle_menu_bar(); return;
    case Command::PopupMenu: window_.show_popup_menu(); return;
    case Command::ResponseTime:
      look.response_time = !look.response_time;
      show_response_time();
      return;
    case Command::CursorShape: look.cursor = after(look.cursor, 3); break;
    case Command::CursorBlink: look.cursor_blink = !look.cursor_blink; break;
    case Command::RuleLines: look.rule_lines = after(look.rule_lines, 4); break;
    default: return;
  }
  view_.set_appearance(look);
}

/// Show the keys of the type of session in the menu Assist > Host Keys.
void SessionFrame::show_keys_menu() {
  constexpr int kAssistMenu = 5;
  // The menus in the order of the type SessionType. A printer has no keys,
  // and its menu is not available.
  constexpr UINT kMenus[] = {IDR_KEYS_3270, IDR_KEYS_5250, IDR_KEYS_VT, IDR_KEYS_3270, IDR_KEYS_5250};
  CMenu source;
  source.LoadMenu(kMenus[static_cast<int>(profile_.type)]);
  translate_menu(source);
  // The popup must not be in two menus, because each one deletes it.
  CMenu& keys = *source.GetSubMenu(0);
  for (UINT i = 0; i < keys.GetMenuItemCount(); ++i) {
    // Show the PC key that has the same function.
    const UINT id = keys.GetMenuItemID(static_cast<int>(i));
    if (id < ID_KEY_FIRST || id > ID_KEY_LAST) {
      continue;
    }
    if (const KeyChord chord = keyboard_.find_chord(kMenuKeys[id - ID_KEY_FIRST]); chord.position != 0) {
      CString text;
      keys.GetMenuString(i, text, MF_BYPOSITION);
      keys.ModifyMenu(i, MF_BYPOSITION | MF_STRING, id, text + _T("\t") + to_window(chord_name(chord)));
    }
  }
  const HMENU popup = keys.m_hMenu;
  source.RemoveMenu(0, MF_BYPOSITION);
  if (assist_menu_ == nullptr) {
    // Later, a program can add menus before this one.
    assist_menu_ = window_.menu().GetSubMenu(kAssistMenu)->m_hMenu;
  }
  CMenu& assist = *CMenu::FromHandle(assist_menu_);
  assist.ModifyMenu(assist.GetMenuItemCount() - 1, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(popup),
                    tr("Host K&eys"));
  assist.EnableMenuItem(assist.GetMenuItemCount() - 1, MF_BYPOSITION | (is_printer(profile_.type) ? MF_GRAYED : MF_ENABLED));
}

/// Move the data that is ready, and paint the result.
void SessionFrame::run() {
  // A message box in this function can start it again.
  if (running_ || !connection_) {
    return;
  }
  running_ = true;
  measure_response();
  bool changed = connection_->run(Connection::Clock::now());
  // A program can wait for a change by the host or by the user.
  app().programs().service().changed(*this, changed);
  if (idle_limit_.ended(connection_->session().info(), changed, IdleLimit::Clock::now())) {
    OnDisconnect();
  }
  changed = print_host_data(false) || changed;
  transfers_.run(changed);
  if (transfers_.has_request()) {
    PostMessage(kTransferMessage);
  }
  if (macros_.run()) {
    // Send the input of the macro now.
    connection_->run(Connection::Clock::now());
    changed = true;
  }
  if (macros_.has_question() && !macro_asked_) {
    macro_asked_ = true;
    PostMessage(kMacroMessage);
  }
  if (changed) {
    view_.refresh();
    update_title();
    update_status();
  }
  measure_response();
  editor_.update_links();
  if (const auto name = printer_start_.update(connection_->session().info()); name && !profile_.printer_link.file.empty()) {
    display_name_ = *name;
    PostMessage(kPrinterMessage);
  }
  if (tls_ != nullptr && !certificate_asked_ && tls_->state() == LinkState::Failed &&
      is_certificate_problem(tls_->problem()) && !tls_->info().certificate.fingerprint.empty()) {
    // The dialog has its own message loop, so it must not start here.
    certificate_asked_ = true;
    PostMessage(kCertificateMessage);
  }
  running_ = false;
}

/// Get the ticket for the automatic sign-on with Kerberos. The session calls
/// this function when the host asks for the ticket.
std::string SessionFrame::kerberos_ticket_of_host() {
  const KerberosTicket ticket = kerberos_ticket("krbsrv400", profile_.host);
  sign_on_error_ = translated(ticket.error);
  return ticket.data;
}

/// Start the printer session of this display, or tell it the new name of the
/// display.
LRESULT SessionFrame::OnStartPrinter(WPARAM, LPARAM) {
  if (profile_.printer_link.file.empty() || is_printer(profile_.type)) {
    return 0;
  }
  if (!app().is_active(printer_)) {
    printer_ = app().start_printer(with_folder(to_window(profile_.printer_link.file), folder()), display_name_, this);
  }
  if (printer_ != nullptr) {
    printer_->print_for(display_name_);
  }
  return 0;
}

bool SessionFrame::can_print_for(const std::string& display_lu) const {
  // A printer with its own name is the same one for each display.
  return is_printer(profile_.type) && (profile_.type == SessionType::Printer5250 || !profile_.lu_names.empty() ||
                                       profile_.display_lu == display_lu);
}

void SessionFrame::print_for(const std::string& display_lu) {
  if (!can_print_for(display_lu)) {
    profile_.display_lu = display_lu;
    make_connection();
  }
  if (!connection_->wanted()) {
    OnConnect();
  }
}

/// Ask the user if the program can use a certificate that has a problem.
LRESULT SessionFrame::OnCertificate(WPARAM, LPARAM) {
  if (tls_ == nullptr || !is_certificate_problem(tls_->problem()) || policies().locks(Lock::Certificates)) {
    return 0;
  }
  const TlsInfo info = tls_->info();
  const CertificateAnswer answer = ask_certificate(tls_->problem(), profile_.host, info, this);
  if (answer == CertificateAnswer::No) {
    return 0;
  }
  if (answer == CertificateAnswer::Always) {
    profile_.tls.trusted_certificate = info.certificate.fingerprint;
  }
  tls_->trust(info.certificate.fingerprint);
  connection_->connect();
  view_.refresh();
  update_status();
  return 0;
}

/// Print the jobs that the host sent, and the text of a VT host for its
/// printer.
/// @param end  True if the connection ends now. Else the function waits for
///             the end of a job.
/// @return True if the function printed a job.
bool SessionFrame::print_host_data(bool end) {
  if (!connection_) {
    return false;
  }
  if (end) {
    connection_->disconnect();
  }
  const auto now = PrintJob::Clock::now();
  Session& session = connection_->session();
  bool printed = false;
  while (const auto job = session.take_job(now)) {
    printing_.print_job(*job);
    printed = true;
  }
  print_job_.add(session.take_printed(), now);
  const std::string text = end ? print_job_.take_all() : print_job_.take(now).value_or("");
  if (text.empty()) {
    return printed;
  }
  if (const CString error = printing_.print_text(text); !error.IsEmpty() && !end) {
    SetMessageText(error);
  }
  return true;
}

// The commands have the order of IndFileOptions::Host.

void SessionFrame::OnTransferHost(UINT id) {
  transfers_.use_host(static_cast<IndFileOptions::Host>(id - ID_TRANSFER_TSO));
}

void SessionFrame::OnUpdateTransferHost(CCmdUI* command) {
  command->Enable(transfers_.has_types());
  command->SetRadio(command->m_nID == ID_TRANSFER_TSO + static_cast<UINT>(transfers_.host()));
}

LRESULT SessionFrame::OnNetwork(WPARAM, LPARAM) {
  run();
  return 0;
}

void SessionFrame::OnTimer(UINT_PTR id) {
  if (id == kRunTimer) {
    run();
  } else {
    CFrameWnd::OnTimer(id);
  }
}

void SessionFrame::OnSetFocus(CWnd*) { view_.SetFocus(); }

// ---------------------------------------------------------------------------
// The texts of the window

CString SessionFrame::summary() const {
  CString out;
  out.Format(_T("%c  %s  %s"), letter_,
             static_cast<LPCTSTR>(path_.IsEmpty() ? CString(tr("(not saved)")) : file_title(path_)),
             static_cast<LPCTSTR>(to_window(profile_.host_name())));
  return out;
}

void SessionFrame::update_title() {
  const Appearance& look = profile_.appearance;
  const Screen& screen = connection_->session().screen();
  CString title = !look.title.empty() ? utf8_to_window(look.title)
                  : path_.IsEmpty()   ? to_window(profile_.host_name())
                                      : file_title(path_);
  if (look.title_letter) {
    title = tr("Session %1 - %2", letter_, title);
  }
  if (!is_printer(profile_.type) && look.title_size) {
    CString size;
    size.Format(_T(" [%d x %d]"), screen.rows(), screen.columns());
    title += size;
  }
  if (const std::string host = connection_->session().title(); !host.empty() && look.title_host) {
    title += _T(" - ") + to_window(host);
  }
  if (!program_title_.IsEmpty()) {
    title = program_title_;
  }
  if (title != title_) {
    title_ = title;
    SetWindowText(title);
  }
}

void SessionFrame::GetMessageString(UINT id, CString& text) const {
  if (id == AFX_IDS_IDLEMESSAGE) {
    text = status_;
  } else if (id >= ID_WINDOW_FIRST && id <= ID_WINDOW_LAST) {
    text = tr("Go to this session");
  } else if (const Action* action = toolbar_.action(id)) {
    text = translated(action_label(*action)) + _T(".");
  } else {
    // The resource has the description and the tip in one text.
    CString both;
    both.LoadString(id);
    text = both.IsEmpty() ? both : tr(static_cast<LPCTSTR>(both)).SpanExcluding(_T("\n"));
  }
}

void SessionFrame::update_status() {
  const CString host = to_window(profile_.host_name());
  const bool has_port = profile_.sna.link == SnaLinkType::None || profile_.sna.link == SnaLinkType::Sdlc;
  CString text;
  switch (connection_->state()) {
    case LinkState::Closed: text = tr("There is no connection."); break;
    case LinkState::Connecting: 
      text = has_port ? tr("Connecting to %1, port %2...", host, profile_.port) : tr("Connecting to %1...", host);
      break;
    case LinkState::Open: 
      text = has_port ? tr("Connected to %1, port %2.", host, profile_.port) : tr("Connected to %1.", host);
      break;
    case LinkState::Failed: break;
  }
  if (connection_->state() != LinkState::Open && !connection_->error().empty()) {
    text =
        translated(connection_->error()) + (connection_->wanted() ? _T(" ") + tr("The program tries again.") : _T(""));
  }
  if (connection_->state() == LinkState::Open && !sign_on_error_.IsEmpty()) {
    text += _T(" ") + sign_on_error_;
  }
  if (const CString macro = macros_.status(); !macro.IsEmpty()) {
    text = macro + _T(" ") + text;
  }
  if (text != status_) {
    status_ = text;
    SetMessageText(text);
  }
  update_security();
}

/// Look if the host answered a request.
void SessionFrame::measure_response() {
  if (response_time_.update(connection_->session().info().inhibit, ResponseTime::Clock::now())) {
    show_response_time();
  }
}

/// Show in the status bar how fast the host answers.
void SessionFrame::show_response_time() {
  CString text;
  if (response_time_.count() == 0) {
    text = tr("No answer measured");
  } else {
    const auto seconds = [](ResponseTime::Time time) { return static_cast<double>(time.count()) / 1000; };
    text.Format(tr("Host %.2f s, average %.2f s"), seconds(response_time_.last()), seconds(response_time_.average()));
  }
  const int pane = status_bar_.CommandToIndex(ID_INDICATOR_RESPONSE);
  // Without the monitor, the pane has no width.
  const bool shown = profile_.appearance.response_time;
  CString widest;
  widest.Format(tr("Host %.2f s, average %.2f s"), 88.88, 88.88);
  const int width = status_text_width(widest);
  status_bar_.SetPaneInfo(pane, ID_INDICATOR_RESPONSE, shown ? SBPS_NORMAL : SBPS_NOBORDERS, shown ? width : 0);
  status_bar_.SetPaneText(pane, shown ? text : CString());
}

/// Show in the status bar if the connection is secure.
void SessionFrame::update_security() {
  CString text;
  if (connection_->state() == LinkState::Open) {
    text = tls_ == nullptr                 ? CString(tr("Not secure"))
           : tls_->info().trusted_by_user ? tr("%1, not verified", to_window(tls_->info().protocol))
                                          : tr("Secure, %1", to_window(tls_->info().protocol));
  }
  if (text != security_) {
    security_ = text;
    status_bar_.SetPaneText(status_bar_.CommandToIndex(ID_INDICATOR_SECURITY), text);
  }
}

// ---------------------------------------------------------------------------
// The profile

bool SessionFrame::save() {
  if (policies().locks(Lock::Profiles)) {
    return false;
  }
  if (path_.IsEmpty()) {
    return save_as();
  }
  window_.read_state();
  IniFile file = file_;
  profile_.write(file);
  if (!write_file(path_, file.text())) {
    MessageBox(tr("The program cannot write the file %1.", path_), tr("Save Session"), MB_ICONEXCLAMATION);
    return false;
  }
  file_ = std::move(file);
  saved_ = profile_;
  update_title();
  app().sessions_changed();
  return true;
}

/// Ask for a name and save the profile.
bool SessionFrame::save_as() {
  CFileDialog dialog(FALSE, _T("ws"), path_.IsEmpty() ? nullptr : static_cast<LPCTSTR>(path_),
                     OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, tr("Session profiles (*.ws)|*.ws||"), this);
  const CString folder = app().folder();
  dialog.m_ofn.lpstrInitialDir = folder;
  if (dialog.DoModal() != IDOK) {
    return false;
  }
  const CString old = std::exchange(path_, dialog.GetPathName());
  if (!save()) {
    path_ = old;
    return false;
  }
  return true;
}

void SessionFrame::OnClose() {
  if (!IsWindowEnabled()) {
    return;  // A dialog is open. It needs this window.
  }
  if (app().programs().service().closing(*this)) {
    return;  // A program decides.
  }
  if ((transfers_.active() || ftp_.active()) && MessageBox(tr("Files move now. Do you want to stop the transfer?"),
                                                           title_, MB_YESNO | MB_ICONQUESTION) != IDYES) {
    return;
  }
  if (policies().locks(Lock::Profiles)) {
    DestroyWindow();  // The user cannot save the changes.
    return;
  }
  // The place of the window is not a reason to ask.
  const auto place = profile_.appearance.window;
  window_.read_state();
  saved_.appearance.window = profile_.appearance.window;
  if (profile_.save_on_exit && !(profile_ == saved_) && !path_.IsEmpty()) {
    if (!save()) {
      return;
    }
  } else if (!(profile_ == saved_)) {
    const int answer = MessageBox(tr("Do you want to save the changes of this session?"), title_,
                                  MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDCANCEL || (answer == IDYES && !save())) {
      profile_.appearance.window = place;
      return;
    }
  }
  DestroyWindow();
}

void SessionFrame::OnDestroy() {
  KillTimer(kRunTimer);
  print_host_data(true);
  editor_.set_session(nullptr);
  macros_.set_session(nullptr);
  pointer_.set_session(nullptr);
  transfers_.set_session(nullptr);
  view_.set_session(nullptr);
  tls_ = nullptr;
  connection_.reset();
  app().remove_session(this);
  if (profile_.printer_link.close && printer_ != nullptr && app().is_active(printer_)) {
    printer_->PostMessage(WM_CLOSE);
  }
  CFrameWnd::OnDestroy();
}

// ---------------------------------------------------------------------------
// The menus

void SessionFrame::OnNew() { app().new_session(this); }
void SessionFrame::OnOpen() { app().open_session(this); }
void SessionFrame::OnManager() { app().show_manager(); }
void SessionFrame::OnAbout() { AboutDialog(this).DoModal(); }

/// Start one more session with the profile of this one.
void SessionFrame::OnRunSame() {
  if (path_.IsEmpty()) {
    app().copy_session(profile_, this);
  } else {
    app().start(path_, this);
  }
}

void SessionFrame::OnEdit(UINT id) { view_.perform(kEditCommands[id - ID_BLOCK_FIRST]); }

void SessionFrame::OnUpdateEdit(CCmdUI* command) {
  command->Enable(editor_.can(kEditCommands[command->m_nID - ID_BLOCK_FIRST]));
}

void SessionFrame::OnEditOptions() {
  if (EditOptionsDialog(profile_, this).DoModal() == IDOK) {
    editor_.set_settings(profile_.edit);
  }
}

/// Write a function to the macro that the user records.
void SessionFrame::record(const Action& action) {
  const auto* command = std::get_if<Command>(&action);
  if (command == nullptr || *command < Command::RecordMacro || *command > Command::StopMacro) {
    macros_.record(action);
  }
}

void SessionFrame::OnMacro(UINT id) { macros_.perform(static_cast<MacroCommand>(id - ID_MACRO_FIRST)); }

void SessionFrame::OnUpdateMacro(CCmdUI* command) {
  const auto macro = static_cast<MacroCommand>(command->m_nID - ID_MACRO_FIRST);
  command->Enable(macros_.can(macro));
  if (macro == MacroCommand::Pause) {
    command->SetCheck(macros_.paused());
  }
}

/// Ask for the text that a macro needs.
/// Ask the user about a transfer that the host waits for.
LRESULT SessionFrame::OnTransferRequest(WPARAM, LPARAM) {
  transfers_.answer_request();
  run();
  return 0;
}

LRESULT SessionFrame::OnMacroQuestion(WPARAM, LPARAM) {
  macros_.ask();
  macro_asked_ = false;
  run();
  return 0;
}

/// Do a function for a script, then send the result to the host.
LRESULT SessionFrame::OnScriptCall(WPARAM, LPARAM parameter) {
  const LRESULT result = macros_.script_call(parameter);
  if (result != 0) {
    run();
    view_.refresh();
  }
  return result;
}

LRESULT SessionFrame::OnScriptEnded(WPARAM, LPARAM) {
  macros_.script_ended();
  return 0;
}

/// Do an action that the user selects in a dialog.
void SessionFrame::OnActionNow() {
  if (ActionNowDialog dialog(keyboard_of(profile_.type), this); dialog.DoModal() == IDOK) {
    view_.perform(dialog.action());
  }
}

void SessionFrame::OnToolbarAction(UINT id) {
  if (const Action* action = toolbar_.action(id)) {
    // The action can change the toolbar.
    const Action copy = *action;
    view_.perform(copy);
  }
}

/// Give the text for the small window above a button.
BOOL SessionFrame::OnToolbarTip(UINT, NMHDR* header, LRESULT* result) {
  const UINT id = static_cast<UINT>(header->idFrom);
  CString text;
  if (const Action* action = toolbar_.action(id)) {
    text = translated(action_label(*action));
  } else if (text.LoadString(id)) {
    text = tr(static_cast<LPCTSTR>(text));
    text = text.Mid(text.Find(_T('\n')) + 1);
  } else {
    return FALSE;
  }
  auto& tip = *reinterpret_cast<TOOLTIPTEXT*>(header);
  lstrcpyn(tip.szText, text, static_cast<int>(std::size(tip.szText)));
  *result = 0;
  return TRUE;
}

void SessionFrame::OnClipboard() { ClipboardDialog(this).DoModal(); }

namespace {

/// Write the items of a menu that changes while the program operates.
/// @param menu   The menu. Its first item has the first command.
/// @param first  The first command.
/// @param texts  The texts of the items. The first character is the key for
///               the item.
void fill_menu(CMenu& menu, UINT first, const std::vector<CString>& texts) {
  while (menu.DeleteMenu(0, MF_BYPOSITION)) {
  }
  UINT id = first;
  for (CString text : texts) {
    text.Replace(_T("&"), _T("&&"));
    menu.AppendMenu(MF_STRING, id++, _T("&") + text);
  }
  if (texts.empty()) {
    menu.AppendMenu(MF_STRING, first, tr("(none)"));
  }
}

/// Put a number before each text.
std::vector<CString> with_numbers(std::vector<CString> texts) {
  for (std::size_t i = 0; i < texts.size(); ++i) {
    CString number;
    number.Format(_T("%u  "), static_cast<unsigned>((i + 1) % 10));
    texts[i] = number + texts[i];
  }
  return texts;
}

/// Return the sessions with a hidden window.
std::vector<SessionFrame*> hidden_sessions() {
  std::vector<SessionFrame*> out = app().sessions();
  std::erase_if(out, [](const SessionFrame* session) { return session->IsWindowVisible() != 0; });
  return out;
}

/// Return the lines about some sessions for a menu.
std::vector<CString> summaries(const std::vector<SessionFrame*>& sessions) {
  std::vector<CString> out;
  std::ranges::transform(sessions, std::back_inserter(out), &SessionFrame::summary);
  return out;
}

}  // namespace

/// Write the sessions, the views and the last profiles to their menus before
/// the menus open.
void SessionFrame::OnInitMenuPopup(CMenu* menu, UINT index, BOOL system) {
  if (system) {
    window_.update_system_menu(*menu);
  }
  const UINT first = system ? 0 : menu->GetMenuItemID(0);
  std::optional<std::vector<CString>> texts;
  if (first == ID_WINDOW_FIRST) {
    texts = summaries(app().sessions());
  } else if (first == ID_WINDOW_SHOW_FIRST) {
    texts = summaries(hidden_sessions());
  } else if (first == ID_RECENT_FIRST) {
    texts = with_numbers(app().recent());
  } else if (first == ID_VIEWS_FIRST) {
    texts.emplace();
    for (const WindowView& view : app().views().all()) {
      texts->push_back(utf8_to_window(view.name));
    }
    texts = with_numbers(std::move(*texts));
  }
  if (texts) {
    fill_menu(*menu, first, *texts);
  }
  CFrameWnd::OnInitMenuPopup(menu, index, system);
  if (texts && texts->empty()) {
    menu->EnableMenuItem(0, MF_BYPOSITION | MF_GRAYED);
  }
  if (first == ID_WINDOW_FIRST) {
    const auto& sessions = app().sessions();
    menu->CheckMenuItem(static_cast<UINT>(std::ranges::find(sessions, this) - sessions.begin()),
                        MF_BYPOSITION | MF_CHECKED);
  }
}

void SessionFrame::OnSysCommand(UINT id, LPARAM lparam) {
  if (!window_.system_command(id)) {
    CFrameWnd::OnSysCommand(id, lparam);
  }
}

/// Show the menu for the menu key of the keyboard. The mouse buttons have
/// the functions that the user selects.
void SessionFrame::OnContextMenu(CWnd*, CPoint point) {
  if (point.x == -1 && point.y == -1) {
    window_.show_popup_menu();
  }
}

/// Go to the window of a session.
/// @param id  The command of the session in the menu Window > Jump.
void SessionFrame::OnJump(UINT id) {
  const auto& sessions = app().sessions();
  if (const std::size_t place = id - ID_WINDOW_FIRST; place < sessions.size()) {
    sessions[place]->show();
  }
}

void SessionFrame::show() {
  hidden_by_user_ = false;
  ShowWindow(IsIconic() ? SW_RESTORE : SW_SHOW);
  ActivateFrame();
  SetForegroundWindow();
}

void SessionFrame::hide() {
  // The user needs one window to show the other ones again.
  if (app().visible_sessions() < 2) {
    return;
  }
  hidden_by_user_ = true;
  ShowWindow(SW_HIDE);
}

void SessionFrame::OnUpdateHide(CCmdUI* command) { command->Enable(app().visible_sessions() > 1); }

/// Show a hidden session.
/// @param id  The command of the session in the menu Window > Show.
void SessionFrame::OnShowHidden(UINT id) {
  const auto sessions = hidden_sessions();
  if (const std::size_t place = id - ID_WINDOW_SHOW_FIRST; place < sessions.size()) {
    sessions[place]->show();
  }
}

/// Use a view.
/// @param id  The command of the view in the menu Window > View.
void SessionFrame::OnUseView(UINT id) {
  const WindowViews views = app().views();
  if (const std::size_t place = id - ID_VIEWS_FIRST; place < views.all().size()) {
    app().use_view(views.all()[place].name);
  }
}

void SessionFrame::OnViewsSetup() { ViewSetupDialog(this).DoModal(); }

/// Start one of the last profiles.
/// @param id  The command of the profile in the menu File > Recent Profiles.
void SessionFrame::OnRecent(UINT id) {
  const std::vector<CString> recent = app().recent();
  if (const std::size_t place = id - ID_RECENT_FIRST; place < recent.size()) {
    app().start(recent[place], this);
  }
}

void SessionFrame::OnWindowSetup() {
  if (window_.setup()) {
    update_title();
  }
}

// The commands of the menu Help show one page each. F1 is a key of the host.

void SessionFrame::OnHelpIndex() { show_help("start"); }
void SessionFrame::OnHelpKeys() { show_help("keys"); }

void SessionFrame::OnHelpTopic(UINT id) {
  show_help(id == ID_HELP_PAGE_COMMANDS ? "commands" : id == ID_HELP_PAGE_PROCEDURES ? "procedures" : "using-help");
}

/// Show a page of the help.
/// @param name  The name of its file.
void SessionFrame::show_help(std::string_view name) {
  if (const HelpPage* page = help_page(name)) {
    HelpWindow::show(*page);
  }
}

void SessionFrame::OnSysColorChange() {
  CFrameWnd::OnSysColorChange();
  toolbar_.use_settings();
  window_.use_settings();
  RecalcLayout();
  view_.set_appearance(profile_.appearance);
}

void SessionFrame::OnSettingChange(UINT what, LPCTSTR section) {
  CFrameWnd::OnSettingChange(what, section);
#ifdef _WIN32
  if (what == SPI_SETHIGHCONTRAST) {
    OnSysColorChange();
  }
#endif
}

/// Show a dialog that changes the look, and use the result.
void SessionFrame::edit_appearance(CDialog&& dialog) {
  if (dialog.DoModal() == IDOK) {
    view_.set_appearance(profile_.appearance);
  }
}

void SessionFrame::OnLanguage() { LanguageDialog(this).DoModal(); }

void SessionFrame::OnFont() {
  const Appearance old = profile_.appearance;
  edit_appearance(FontDialog(profile_, this));
  if (!profile_.appearance.automatic_font && !(profile_.appearance == old)) {
    window_.fit();
  }
}

void SessionFrame::OnColors() { edit_appearance(ColorsDialog(profile_, this)); }
void SessionFrame::OnCursor() { edit_appearance(CursorDialog(profile_, this)); }

void SessionFrame::OnTrace() {
  // A VT host sends ASCII, which needs no code page.
  const CodePage* page = profile_.type == SessionType::DisplayVt ? nullptr : CodePage::find(profile_.code_page);
  TraceDialog(connection_->session().trace(), page, this).DoModal();
}

void SessionFrame::OnConfigure() {
  Profile changed = profile_;
  if (SessionDialog(changed, this).DoModal() != IDOK || changed == profile_) {
    return;
  }
  use_link_settings(changed);
}

/// Ask for a different host and connect to it.
void SessionFrame::OnQuickConnect() {
  Profile changed = profile_;
  if (QuickConnectDialog(changed, this).DoModal() == IDOK) {
    use_link_settings(changed);
    if (!connection_->wanted()) {
      OnConnect();
    }
  }
}

/// Use new parameters. The connection ends, and the session connects again.
void SessionFrame::use_link_settings(const Profile& changed) {
  const bool was_wanted = connection_->wanted();
  if (changed == profile_) {
    return;
  }
  if (connection_->state() == LinkState::Open &&
      MessageBox(tr("The new parameters end the connection to the host. Do you want to continue?"), title_,
                 MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
    return;
  }
  profile_ = changed;
  make_connection();
  if (was_wanted || profile_.auto_connect) {
    OnConnect();
  }
  app().sessions_changed();
}

void SessionFrame::OnConnect() {
  if (profile_.host_name().empty()) {
    OnConfigure();
    return;
  }
  if (!ask_passwords()) {
    return;
  }
  certificate_asked_ = false;
  sign_on_error_.Empty();
  connection_->connect();
  macros_.connected(std::exchange(first_macro_, {}));
  view_.refresh();
  update_status();
}

/// Ask for the passwords that the connection needs.
/// @return False if the user does not want to connect.
bool SessionFrame::ask_passwords() {
  const std::string key_file = profile_.tls.client_file();
  if (tls_ != nullptr && key_file_needs_password(key_file)) {
    PasswordDialog dialog(tr("Private Key"),
                          tr("The private key in this file has a password:\n%1", to_window(key_file)), tr("Cancel"),
                          this);
    if (dialog.DoModal() != IDOK) {
      return false;
    }
    tls_->set_key_password(dialog.password());
  }
  if (profile_.wants_password() && !profile_.sna.active()) {
    // Without a password, the host shows its sign-on screen.
    PasswordDialog dialog(profile_, this);
    connection_->session().set_password(dialog.DoModal() == IDOK ? dialog.password() : "");
  }
  return true;
}

void SessionFrame::OnSnaStatus() { SnaStatusDialog(app().nodes(), this).DoModal(); }

void SessionFrame::OnSecurity() {
  CString text;
  if (profile_.sna.active()) {
    text = tr("SNA connections have no security. Other computers on the network can read the data and the passwords.");
  } else if (tls_ == nullptr) {
    text = tr("The settings of this session have no security. Other computers on the network can read the data and "
           "the passwords. You can select TLS in the link parameters.");
  } else if (connection_->state() != LinkState::Open) {
    text = tr("There is no connection now.");
  } else if (tls_->info().trusted_by_user) {
    text =
        tr("The connection uses encryption, but the certificate of the host has a problem. You decided to trust it.");
  } else {
    text = tr("The connection is secure. This computer trusts the certificate of the host.");
  }
  HostCertificateDialog(text, tls_ != nullptr ? tls_->info() : TlsInfo{}, false, this).DoModal();
}

void SessionFrame::OnDisconnect() {
  connection_->disconnect();
  view_.refresh();
  update_status();
}

void SessionFrame::OnToggleConnection() {
  if (connection_->wanted()) {
    OnDisconnect();
  } else {
    OnConnect();
  }
}

void SessionFrame::OnUpdateToggleConnection(CCmdUI* command) {
  command->SetText(connection_ && connection_->wanted() ? tr("&Disconnect") : tr("&Connect"));
}

void SessionFrame::OnAutoConnect() { profile_.auto_connect = !profile_.auto_connect; }
void SessionFrame::OnUpdateAutoConnect(CCmdUI* command) { command->SetCheck(profile_.auto_connect); }
void SessionFrame::OnMenuKey(UINT id) { view_.press(kMenuKeys[id - ID_KEY_FIRST]); }

}  // namespace openpcomm
