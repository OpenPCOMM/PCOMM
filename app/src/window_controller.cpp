// SPDX-License-Identifier: AGPL-3.0-only
#include "window_controller.h"

#include <algorithm>
#include <utility>

#include "../res/resource.h"
#include "language.h"
#include "policies.h"
#include "text.h"
#include "window_dialogs.h"

namespace openpcomm {

namespace {

/// The styles that a full screen does not have.
constexpr DWORD kBorder = WS_CAPTION | WS_THICKFRAME;

/// The commands in the system menu. Windows permits only numbers below
/// 0xF000 that are multiples of 16.
struct SystemCommand {
  UINT id;
  UINT command;
  const TCHAR* text;
};
constexpr SystemCommand kSystemCommands[] = {
    {0x10, ID_VIEW_MENU_BAR, N_("&Menu Bar")},
    {0x20, ID_VIEW_TOOLBAR, N_("&Tool Bar")},
    {0x30, ID_VIEW_STATUS_BAR, N_("Status &Bar")},
    {0x40, ID_VIEW_FULL_SCREEN, N_("&Full Screen")},
};

/// Return the place of a window when it is not minimized or maximized.
std::array<int, 4> window_place(CWnd& window) {
  WINDOWPLACEMENT place{};
  place.length = sizeof place;
  window.GetWindowPlacement(&place);
  const CRect rect(place.rcNormalPosition);
  return {rect.left, rect.top, rect.Width(), rect.Height()};
}

/// Return the rectangle of the display that shows a window. Windows 95 knows
/// only one display, thus the program gets the functions at run time.
CRect display_of(HWND window) {
#ifdef _WIN32
  struct DisplayInfo {
    DWORD size;
    RECT all, work;
    DWORD flags;
  };
  using FromWindow = HANDLE(WINAPI*)(HWND, DWORD);
  using GetInfo = BOOL(WINAPI*)(HANDLE, DisplayInfo*);
  constexpr DWORD kNearest = 2;
  const HMODULE user = ::GetModuleHandle(_T("user32.dll"));
  const auto from_window = reinterpret_cast<FromWindow>(reinterpret_cast<void*>(::GetProcAddress(user, "MonitorFromWindow")));
  const auto get_info = reinterpret_cast<GetInfo>(reinterpret_cast<void*>(::GetProcAddress(user, "GetMonitorInfoA")));
  DisplayInfo info{sizeof(DisplayInfo), {}, {}, 0};
  if (from_window != nullptr && get_info != nullptr && get_info(from_window(window, kNearest), &info)) {
    return info.all;
  }
#else
  (void)window;
#endif
  return {0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
}

}  // namespace

void WindowController::attach() {
  menu_ = frame_.GetMenu()->m_hMenu;
  if (CMenu* const system = frame_.GetSystemMenu(FALSE)) {
    system->AppendMenu(MF_SEPARATOR);
    for (const SystemCommand& item : kSystemCommands) {
      system->AppendMenu(MF_STRING, item.id, tr(item.text));
    }
  }
}

/// Show or hide the menu and the bars, for the normal window or for the full
/// screen.
void WindowController::show_parts() {
  const Appearance& look = profile_.appearance;
  const bool parts = !full_screen_ || look.full_screen_bars;
  const HMENU wanted = look.menu_bar && parts ? menu_ : nullptr;
  if (::GetMenu(frame_.m_hWnd) != wanted) {
    ::SetMenu(frame_.m_hWnd, wanted);
  }
  // A full screen has no border.
  view_.ModifyStyleEx(full_screen_ ? WS_EX_CLIENTEDGE : 0, full_screen_ ? 0 : WS_EX_CLIENTEDGE, SWP_FRAMECHANGED);
  frame_.ShowControlBar(&toolbar_.bar(), look.toolbar && parts, FALSE);
  frame_.ShowControlBar(&status_bar_, look.status_bar && parts, FALSE);
}

/// Show the icon of the user, or the one of the program.
void WindowController::use_icon() {
  const HICON old = std::exchange(icon_, nullptr);
  if (const std::string& file = profile_.appearance.icon_file; !file.empty()) {
    icon_ = static_cast<HICON>(::LoadImage(nullptr, with_folder(to_window(file), folder_()), IMAGE_ICON, 0, 0,
                                           LR_LOADFROMFILE | LR_DEFAULTSIZE));
  }
  const HICON shown = icon_ != nullptr ? icon_ : AfxGetApp()->LoadIcon(IDR_SESSION);
  frame_.SetIcon(shown, TRUE);
  frame_.SetIcon(shown, FALSE);
  if (old != nullptr) {
    ::DestroyIcon(old);
  }
}

void WindowController::use_settings() {
  use_icon();
  show_parts();
}

void WindowController::read_state() {
  Appearance& look = profile_.appearance;
  if (full_screen_) {
    look.window = normal_place_;
    return;
  }
  look.toolbar = toolbar_.bar().IsWindowVisible() != 0;
  look.status_bar = status_bar_.IsWindowVisible() != 0;
  look.window = window_place(frame_);
}

void WindowController::fit() {
  if (full_screen_) {
    return;
  }
  Appearance look = profile_.appearance;
  look.automatic_font = false;
  view_.set_appearance(look);
  frame_.RecalcLayout();
  CRect view, window;
  view_.GetWindowRect(&view);
  frame_.GetWindowRect(&window);
  CSize size = window.Size() + view_.ideal_size() - view.Size();
  if (look.toolbar) {
    size.cx = std::max<int>(size.cx, toolbar_.bar().full_width() + window.Width() - view.Width());
  }
  frame_.SetWindowPos(nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER);
  view_.set_appearance(profile_.appearance);
}

void WindowController::toggle_menu_bar() {
  profile_.appearance.menu_bar = !profile_.appearance.menu_bar;
  show_parts();
}

void WindowController::toggle_full_screen() {
  if (!full_screen_) {
    read_state();
    was_zoomed_ = frame_.IsZoomed() != 0;
    normal_place_ = profile_.appearance.window;
    const CRect display = display_of(frame_.m_hWnd);
    if (was_zoomed_) {
      frame_.ShowWindow(SW_RESTORE);
    }
    full_screen_ = true;
    frame_.ModifyStyle(kBorder, 0);
    show_parts();
    frame_.SetWindowPos(&CWnd::wndTop, display.left, display.top, display.Width(), display.Height(), SWP_FRAMECHANGED);
    return;
  }
  full_screen_ = false;
  frame_.ModifyStyle(0, kBorder);
  show_parts();
  frame_.SetWindowPos(nullptr, normal_place_[0], normal_place_[1], normal_place_[2], normal_place_[3],
                      SWP_NOZORDER | SWP_FRAMECHANGED);
  if (was_zoomed_) {
    frame_.ShowWindow(SW_MAXIMIZE);
  }
}

void WindowController::show_popup_menu() {
  CMenu source;
  source.LoadMenu(IDR_SESSION_POPUP);
  translate_menu(source);
  CPoint place;
  ::GetCursorPos(&place);
  CRect window;
  view_.GetWindowRect(&window);
  if (!window.PtInRect(place)) {
    // A key can also show the menu.
    place = window.TopLeft();
  }
  // The frame owns the menu, thus it enables the commands.
  source.GetSubMenu(0)->TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, place.x, place.y, &frame_);
}

// ---------------------------------------------------------------------------
// The system menu

void WindowController::update_system_menu(CMenu& menu) const {
  const Appearance& look = profile_.appearance;
  const bool parts = !full_screen_ || look.full_screen_bars;
  const bool on[] = {look.menu_bar && parts, toolbar_.bar().IsWindowVisible() != 0, status_bar_.IsWindowVisible() != 0,
                     full_screen_};
  for (std::size_t i = 0; i < std::size(kSystemCommands); ++i) {
    const auto& [id, command, text] = kSystemCommands[i];
    menu.CheckMenuItem(id, MF_BYCOMMAND | (on[i] ? MF_CHECKED : MF_UNCHECKED));
    menu.EnableMenuItem(id, MF_BYCOMMAND | (policies().locks(lock_of_command(command)) ? MF_GRAYED : MF_ENABLED));
  }
}

bool WindowController::system_command(UINT id) {
  const auto found = std::ranges::find(kSystemCommands, id & 0xfff0U, &SystemCommand::id);
  if (found == std::end(kSystemCommands)) {
    return false;
  }
  frame_.PostMessage(WM_COMMAND, found->command);
  return true;
}

// ---------------------------------------------------------------------------
// The views

WindowState WindowController::state(char letter) {
  read_state();
  const Appearance& look = profile_.appearance;
  const bool zoomed = full_screen_ ? was_zoomed_ : frame_.IsZoomed() != 0;
  const auto show = frame_.IsIconic() ? WindowState::Show::Minimized
                    : zoomed          ? WindowState::Show::Maximized
                                      : WindowState::Show::Normal;
  return {letter, look.window, show, look.font, look.automatic_font, look.font_height};
}

void WindowController::use_state(const WindowState& state) {
  if (full_screen_) {
    toggle_full_screen();
  }
  Appearance& look = profile_.appearance;
  look.font = state.font.empty() ? look.font : state.font;
  look.automatic_font = state.automatic_font;
  look.font_height = state.font_height;
  constexpr UINT kShow[] = {SW_SHOWNORMAL, SW_SHOWMINNOACTIVE, SW_SHOWMAXIMIZED};
  WINDOWPLACEMENT place{};
  place.length = sizeof place;
  frame_.GetWindowPlacement(&place);
  place.showCmd = kShow[static_cast<int>(state.show)];
  if (state.place[2] > 0 && state.place[3] > 0) {
    place.rcNormalPosition = CRect(CPoint(state.place[0], state.place[1]), CSize(state.place[2], state.place[3]));
  }
  frame_.SetWindowPlacement(&place);
  view_.set_appearance(look);
}

bool WindowController::setup() {
  read_state();
  if (WindowSetupDialog(profile_, folder_(), &frame_).DoModal() != IDOK) {
    return false;
  }
  use_settings();
  return true;
}

}  // namespace openpcomm
