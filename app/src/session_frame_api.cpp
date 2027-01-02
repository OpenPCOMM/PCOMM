// SPDX-License-Identifier: AGPL-3.0-only
// The functions of a session window for other programs. They do not show
// message boxes, because the other program waits for the answer.
#include "app.h"
#include "session_frame.h"
#include "text.h"

namespace openpcomm {

bool SessionFrame::open_for_program(ApiShow show) {
  if (!make_window()) {
    return false;
  }
  constexpr int kShow[] = {SW_SHOWNORMAL, SW_HIDE, SW_SHOWMINNOACTIVE, SW_SHOWMAXIMIZED};
  ShowWindow(kShow[static_cast<int>(show)]);
  if (profile_.auto_connect && !profile_.host_name().empty()) {
    PostMessage(kProgramMessage, kConnect);
  }
  update_status();
  return true;
}

ApiResult SessionFrame::stop_for_program(ApiSave save) {
  if (!IsWindowEnabled()) {
    return ApiResult::Busy;  // A dialog is open.
  }
  const bool saves = save == ApiSave::Save || (save == ApiSave::AsProfile && profile_.save_on_exit);
  PostMessage(kProgramMessage, saves ? kSaveAndStop : kStop);
  return ApiResult::Ok;
}

/// Do a function for a program after the program got its answer.
LRESULT SessionFrame::OnProgramRequest(WPARAM work, LPARAM) {
  switch (static_cast<ProgramWork>(work)) {
    case kConnect:
      if (!connection_->wanted()) {
        OnConnect();
      }
      break;
    case kPlay: macros_.play(std::exchange(program_macro_, {})); break;
    case kSaveAndStop:
      if (!path_.IsEmpty()) {
        save();
      }
      [[fallthrough]];
    case kStop: DestroyWindow(); break;
  }
  return 0;
}

ApiSession SessionFrame::describe() const {
  ApiSession out;
  out.letter = static_cast<char>(letter_);
  out.name = window_to_utf8(path_.IsEmpty() ? to_window(profile_.host_name()) : file_title(path_));
  out.profile = window_to_utf8(path_);
  out.type = profile_.type;
  out.rows = profile_.screen_size.rows;
  out.columns = profile_.screen_size.columns;
  out.code_page = profile_.code_page;
  out.permitted = profile_.permits_programs;
  out.playing = macros_.playing();
  out.macro_failed = macros_.failed();
  const auto lock = [](int key, int state, int bit) { return (GetKeyState(key) & state) != 0 ? bit : 0; };
  out.key_locks = static_cast<std::uint8_t>(lock(VK_CAPITAL, 1, 1) | lock(VK_NUMLOCK, 1, 2) | lock(VK_SHIFT, 0x8000, 4));
  out.host = profile_.host;
  out.port = profile_.port;
  out.secure = profile_.tls.secure();
  out.window = reinterpret_cast<ULONG_PTR>(m_hWnd);
#ifdef _WIN32
  out.process = GetCurrentProcessId();
#endif
  if (connection_) {
    const Session& session = connection_->session();
    out.rows = session.screen().rows();
    out.columns = session.screen().columns();
    out.connected = connection_->state() == LinkState::Open;
    out.wanted = connection_->wanted();
    out.lu_name = session.info().lu_name;
  }
  if (out.lu_name.empty()) {
    out.lu_name = profile_.lu_names;
  }
  return out;
}

void SessionFrame::flush() {
  run();
  view_.refresh();
}

void SessionFrame::beep() {
  if (profile_.appearance.sound) {
    MessageBeep(MB_OK);
  }
}

ApiResult SessionFrame::connect(bool connect) {
  if (!connect) {
    OnDisconnect();
  } else if (profile_.host_name().empty()) {
    return ApiResult::BadParameter;
  } else {
    PostMessage(kProgramMessage, kConnect);
  }
  return ApiResult::Ok;
}

ApiResult SessionFrame::play(const std::string& name) {
  if (policies().locks(Lock::PlayMacros)) {
    return ApiResult::NotSupported;
  }
  if (!macros_.has(name)) {
    return ApiResult::NotFound;
  }
  program_macro_ = name;
  PostMessage(kProgramMessage, kPlay);
  return ApiResult::Ok;
}

ApiResult SessionFrame::play_text(const std::string& text) {
  return macros_.playing() ? ApiResult::Busy : macros_.play_text(text) ? ApiResult::Ok : ApiResult::Failed;
}

/// Give a click to a program that asked for the clicks.
/// @return True if the click must have no other effect.
bool SessionFrame::take_click(const MouseClick& click, int position) {
  using Button = MouseEvent::Button;
  const int button = click.button == Button::Left    ? kLeftClick
                     : click.button == Button::Right ? kRightClick
                                                     : kMiddleClick;
  return app().programs().service().take_click(*this, button | (click.twice ? kDoubleClick : kSingleClick), position);
}

/// Tell a program that the user selected its command.
void SessionFrame::OnProgramMenu(UINT id) {
  if (on_program_menu_) {
    on_program_menu_(id);
  }
}

/// Keep the state that the program gave to its command.
void SessionFrame::OnUpdateProgramMenu(CCmdUI* command) { command->m_bEnableChanged = TRUE; }

ApiResult SessionFrame::perform(ApiCommand command) {
  switch (command) {
    case ApiCommand::PrintScreen: PostMessage(WM_COMMAND, ID_SCREEN_PRINT); return ApiResult::Ok;
    case ApiCommand::Jump:
      ActivateFrame();
      SetForegroundWindow();
      return ApiResult::Ok;
    default: return ApiResult::NotSupported;
  }
}

ApiResult SessionFrame::transfer(bool send, const std::string& command, int timeout) {
  return transfers_.start_command(send, command, timeout);
}

ApiWindow SessionFrame::window() {
  ApiWindow out;
  const CRect place = [this] {
    CRect rect;
    GetWindowRect(&rect);
    return rect;
  }();
  out.flags = (IsWindowVisible() ? ApiWindow::kVisible : ApiWindow::kInvisible) |
              (GetForegroundWindow() == this ? ApiWindow::kActive : ApiWindow::kInactive) |
              (IsIconic() ? ApiWindow::kMinimized : IsZoomed() ? ApiWindow::kMaximized : ApiWindow::kRestored);
  out.x = place.left;
  out.y = place.top;
  out.width = place.Width();
  out.height = place.Height();
  out.window = reinterpret_cast<ULONG_PTR>(m_hWnd);
  CString title;
  GetWindowText(title);
  out.title = window_to_utf8(title);
  const CSize cell = view_.cell_size();
  out.font_width = cell.cx;
  out.font_height = cell.cy;
  CRect screen = view_.screen_rect();
  view_.ClientToScreen(&screen);
  out.screen_x = screen.left;
  out.screen_y = screen.top;
  out.screen_width = screen.Width();
  out.screen_height = screen.Height();
  return out;
}

ApiResult SessionFrame::set_window(const ApiWindow& wanted) {
  const auto has = [&wanted](int flag) { return (wanted.flags & flag) != 0; };
  constexpr int kStates = ApiWindow::kMinimized | ApiWindow::kMaximized | ApiWindow::kRestored;
  if (has(kStates)) {
    ShowWindow(has(ApiWindow::kMinimized) ? SW_MINIMIZE : has(ApiWindow::kMaximized) ? SW_MAXIMIZE : SW_RESTORE);
  }
  const UINT flags = SWP_NOACTIVATE | (has(ApiWindow::kSize) ? 0 : SWP_NOSIZE) | (has(ApiWindow::kMove) ? 0 : SWP_NOMOVE) |
                     (has(ApiWindow::kOrder) ? 0 : SWP_NOZORDER) | (has(ApiWindow::kVisible) ? SWP_SHOWWINDOW : 0) |
                     (has(ApiWindow::kInvisible) ? SWP_HIDEWINDOW : 0);
  const HWND behind = wanted.behind == ApiWindow::kFront  ? HWND_TOP
                      : wanted.behind == ApiWindow::kBack ? HWND_BOTTOM
                                                          : reinterpret_cast<HWND>(static_cast<ULONG_PTR>(wanted.behind));
  if (!::SetWindowPos(m_hWnd, behind, wanted.x, wanted.y, wanted.width, wanted.height, flags)) {
    return ApiResult::Failed;
  }
  if (has(ApiWindow::kActive)) {
    SetForegroundWindow();
  } else if (has(ApiWindow::kInactive) && GetForegroundWindow() == this) {
    if (CWnd* const next = GetWindow(GW_HWNDNEXT)) {
      next->SetForegroundWindow();
    }
  }
  return ApiResult::Ok;
}

ApiResult SessionFrame::rename(ApiName, const std::string& text) {
  // The task bar has the same name as the window.
  program_title_ = utf8_to_window(text);
  title_.Empty();
  update_title();
  return ApiResult::Ok;
}

}  // namespace openpcomm
