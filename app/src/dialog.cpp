// SPDX-License-Identifier: AGPL-3.0-only
#include "dialog.h"

#include <utility>

#include "help.h"
#include "language.h"
#include "text.h"

namespace openpcomm {
namespace {

/// Call a function for each control of a dialog.
/// @param function  A function with the parameters CWnd& and CRect, which is
///                  the place of the control in the dialog.
template <typename Function>
void for_each_control(CWnd& dialog, const Function& function) {
  for (HWND window = ::GetWindow(dialog.m_hWnd, GW_CHILD); window != nullptr; window = ::GetWindow(window, GW_HWNDNEXT)) {
    CRect place;
    ::GetWindowRect(window, &place);
    dialog.ScreenToClient(&place);
    function(window, place);
  }
}

/// The types of controls that have a text of the program.
enum class TextControl { None, Label, Button, Check, Group };

/// Return the type of a control.
TextControl type_of(HWND window) {
  TCHAR name[16]{};
  ::GetClassName(window, name, 16);
  const auto style = static_cast<DWORD>(::GetWindowLong(window, GWL_STYLE));
  if (_tcsicmp(name, _T("Static")) == 0) {
    return (style & SS_TYPEMASK) <= SS_RIGHT || (style & SS_TYPEMASK) == SS_LEFTNOWORDWRAP ? TextControl::Label : TextControl::None;
  }
  if (_tcsicmp(name, _T("Button")) != 0) {
    return TextControl::None;
  }
  switch (style & 0xfU) {
    case BS_PUSHBUTTON:
    case BS_DEFPUSHBUTTON: return TextControl::Button;
    case BS_GROUPBOX: return TextControl::Group;
    case BS_OWNERDRAW: return TextControl::None;
    default: return TextControl::Check;
  }
}

/// Return true if the program does not change the text of a label.
bool is_fixed(HWND label) { return static_cast<short>(::GetDlgCtrlID(label)) == -1; }

/// The largest change of the width of a dialog, in percent.
constexpr int kWidest = 170;

CString text_of(HWND window) {
  CString out;
  const int length = ::GetWindowTextLength(window);
  ::GetWindowText(window, out.GetBuffer(length), length + 1);
  out.ReleaseBuffer();
  return out;
}

}  // namespace

/// Return the first text that does not fit in its control, or an empty text.
/// @param percent  The new width, in percent of the width now.
std::string Dialog::misfit(int percent) {
  CClientDC dc(this);
  CFont* const old = dc.GetCurrentFont();
  std::string out;
  for_each_control(*this, [&](HWND window, const CRect& place) {
    const TextControl type = type_of(window);
    const CString text = type == TextControl::None ? CString() : text_of(window);
    // Only a screen reader uses a label that does not show.
    const bool hidden = (::GetWindowLong(window, GWL_STYLE) & WS_VISIBLE) == 0 && is_fixed(window);
    if (text.IsEmpty() || hidden || !out.empty()) {
      return;
    }
    ::SelectObject(dc.m_hDC, reinterpret_cast<HGDIOBJ>(::SendMessage(window, WM_GETFONT, 0, 0)));
    const int line = dc.GetTextExtent(_T("X"), 1).cy;
    // A button has a border, and a check box has a square before the text.
    const int extra = type == TextControl::Label ? 0 : type == TextControl::Check ? line + 6 : 10;
    const int width = place.Width() * percent / 100 - extra;
    const bool lines = type == TextControl::Label && place.Height() >= 2 * line;
    CRect need(0, 0, width, 0);
    dc.DrawText(text, &need, DT_CALCRECT | (lines ? DT_WORDBREAK : DT_SINGLELINE));
    if (need.Width() > width || (lines && need.Height() > place.Height() + 2)) {
      out = window_to_utf8(text);
    }
  });
  dc.SelectObject(old);
  return out;
}

/// Return the numbers of the controls that a person cannot use without a
/// mouse or without a display. Windows gives the text of the label before a
/// control to the screen reader, also if the label is hidden.
std::string Dialog::without_name() {
  std::string out;
  HWND before = nullptr;
  for_each_control(*this, [&](HWND window, const CRect&) {
    const HWND label = std::exchange(before, window);
    TCHAR name[32]{};
    ::GetClassName(window, name, 32);
    if (_tcsicmp(name, _T("Static")) == 0) {
      return;
    }
    const auto style = static_cast<DWORD>(::GetWindowLong(window, GWL_STYLE));
    const TextControl type = type_of(window);
    const bool radio = type == TextControl::Check &&
                       ((style & 0xfU) == BS_RADIOBUTTON || (style & 0xfU) == BS_AUTORADIOBUTTON);
    const bool named = type != TextControl::None || (label != nullptr && type_of(label) == TextControl::Label &&
                                                     (!is_fixed(label) || ::GetWindowTextLength(label) > 0));
    // The arrow keys select the radio buttons of a group.
    const bool selectable = type == TextControl::Group || radio || (style & WS_TABSTOP) != 0;
    if (!named || !selectable) {
      out += (out.empty() ? "" : ", ") + std::to_string(::GetDlgCtrlID(window)) + (named ? " (no Tab)" : " (no name)");
    }
  });
  return out;
}

/// Make the dialog and all controls wider.
void Dialog::widen(int percent) {
  for_each_control(*this, [percent](HWND window, const CRect& place) {
    // The height of a combo box in the resource includes its list. Windows
    // keeps that height when only the width changes.
    const int left = place.left * percent / 100;
    TCHAR name[16]{};
    ::GetClassName(window, name, 16);
    int height = place.Height();
    if (_tcsicmp(name, _T("ComboBox")) == 0) {
      CRect list;
      ::SendMessage(window, CB_GETDROPPEDCONTROLRECT, 0, reinterpret_cast<LPARAM>(&list));
      height = list.Height() > height ? list.Height() : height;
    }
    ::SetWindowPos(window, nullptr, left, place.top, place.right * percent / 100 - left, height,
                   SWP_NOZORDER | SWP_NOACTIVATE);
  });
  CRect place, inside;
  GetWindowRect(&place);
  GetClientRect(&inside);
  const int more = inside.Width() * (percent - 100) / 100;
  SetWindowPos(nullptr, place.left - more / 2 > 0 ? place.left - more / 2 : 0, place.top, place.Width() + more,
               place.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
}

/// Show the page of the help for this dialog.
void Dialog::show_help() {
  if (const HelpPage* page = help_page(LOWORD(reinterpret_cast<ULONG_PTR>(m_lpszTemplateName)))) {
    HelpWindow::show(*page);
  }
}

/// Add the button for the help near the button that closes the dialog, if
/// there is sufficient space. The resources do not have this button.
void Dialog::add_help_button() {
  CWnd* const near_button = GetDlgItem(IDOK) != nullptr ? GetDlgItem(IDOK) : GetDlgItem(IDCANCEL);
  if (near_button == nullptr || help_page(LOWORD(reinterpret_cast<ULONG_PTR>(m_lpszTemplateName))) == nullptr) {
    return;
  }
  CRect space(4, 4, 7, 7);  // Between two buttons, and at the edge of the dialog.
  MapDialogRect(&space);
  CRect first;
  near_button->GetWindowRect(&first);
  ScreenToClient(&first);
  const auto is_free = [&](CRect place) {
    bool out = place.left >= space.right && place.top >= space.bottom;
    place.InflateRect(space.left - 1, 0);
    for_each_control(*this, [&](HWND, const CRect& other) {
      CRect both;
      out = out && !both.IntersectRect(&place, &other);
    });
    return out;
  };
  // Look at the places on the left, and then at the one above the button.
  CRect place = first;
  const int step = space.left;
  do {
    place.OffsetRect(-step, 0);
  } while (place.left >= space.right && !is_free(place));
  if (!is_free(place)) {
    place = first;
    place.OffsetRect(0, -first.Height() - step);
    if (!is_free(place)) {
      return;
    }
  }
  const HWND button =
      ::CreateWindow(_T("BUTTON"), _T("Help"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, place.left,
                     place.top, place.Width(), place.Height(), m_hWnd,
                     reinterpret_cast<HMENU>(static_cast<ULONG_PTR>(IDHELP)), AfxGetInstanceHandle(), nullptr);
  ::SendMessage(button, WM_SETFONT, ::SendMessage(near_button->m_hWnd, WM_GETFONT, 0, 0), FALSE);
  // The button is the last one for the key Tab.
  ::SetWindowPos(button, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

BOOL Dialog::OnCommand(WPARAM wparam, LPARAM lparam) {
  if (wparam == IDHELP) {
    show_help();
    return TRUE;
  }
  return CDialog::OnCommand(wparam, lparam);
}

BOOL Dialog::PreTranslateMessage(MSG* message) {
  if (message->message == WM_KEYDOWN && message->wParam == VK_F1) {
    show_help();
    return TRUE;
  }
  return CDialog::PreTranslateMessage(message);
}

BOOL Dialog::OnInitDialog() {
  const BOOL out = CDialog::OnInitDialog();
  add_help_button();
  if (translation().empty()) {
    return out;
  }
  CString title;
  GetWindowText(title);
  SetWindowText(tr(static_cast<LPCTSTR>(title)));
  const bool own_font = program_charset() != DEFAULT_CHARSET;
  if (own_font) {
    SetFont(&program_font());
  }
  for_each_control(*this, [own_font](HWND window, const CRect&) {
    if (own_font) {
      ::SendMessage(window, WM_SETFONT, reinterpret_cast<WPARAM>(program_font().GetSafeHandle()), FALSE);
    }
    if (const CString text = type_of(window) == TextControl::None ? CString() : text_of(window); !text.IsEmpty()) {
      ::SetWindowText(window, tr(static_cast<LPCTSTR>(text)));
    }
  });
  int percent = 100;
  while (percent < kWidest && !misfit(percent).empty()) {
    percent += 5;
  }
  if (percent > 100) {
    widen(percent);
  }
  return out;
}

std::string check_dialogs(UINT first, UINT last) {
  std::string out;
  for (UINT id = first; id <= last; ++id) {
    Dialog dialog;
    if (dialog.Create(id)) {
      if (const std::string text = dialog.without_name(); !text.empty()) {
        out += std::to_string(id) + ": controls for the keyboard or a screen reader: " + text + "\n";
      }
      dialog.DestroyWindow();
    }
  }
  for (const ProgramLanguage& language : program_languages()) {
    if (!can_show(language)) {
      continue;
    }
    use_language(std::string(language.code));
    for (UINT id = first; id <= last; ++id) {
      Dialog dialog;
      const std::string start = std::string(language.code) + " " + std::to_string(id) + ": ";
      if (!dialog.Create(id)) {
        out += start + "the dialog does not open\n";
      } else if (const std::string text = dialog.misfit(100); !text.empty()) {
        out += start + text + "\n";
      }
      dialog.DestroyWindow();
    }
  }
  return out;
}

}  // namespace openpcomm
