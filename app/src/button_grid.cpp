// SPDX-License-Identifier: AGPL-3.0-only
#include "button_grid.h"

#include <algorithm>
#include <utility>

#include "high_contrast.h"
#include "language.h"
#include "text.h"

namespace openpcomm {

namespace {

/// Return the class for windows without a background.
LPCTSTR plain_class() { return AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW)); }

/// Return black or white: the one that the user can read on a color.
COLORREF text_color_on(std::uint32_t color) {
  const int light = 30 * static_cast<int>(color >> 16 & 0xff) + 59 * static_cast<int>(color >> 8 & 0xff) +
                    11 * static_cast<int>(color & 0xff);
  return light > 128 * 100 ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

}  // namespace

// ---------------------------------------------------------------------------
// ButtonGrid

CString button_text(const ActionButton& button) {
  const bool own = button.label.empty() &&
                   (std::holds_alternative<TypeText>(button.action) || std::holds_alternative<RunMacro>(button.action));
  return own ? utf8_to_window(button.text()) : translated(button.text());
}

BEGIN_MESSAGE_MAP(ButtonGrid, ItemWindow)
  ON_WM_PAINT()
  ON_WM_LBUTTONDOWN()
  ON_WM_LBUTTONDBLCLK()
  ON_WM_LBUTTONUP()
  ON_WM_RBUTTONUP()
  ON_WM_MOUSEACTIVATE()
END_MESSAGE_MAP()

void ButtonGrid::show(Keypad::Pad buttons, int columns) {
  buttons_ = std::move(buttons);
  columns_ = columns;
  selected_ = std::min(std::max(selected_, 0), static_cast<int>(buttons_.size()) - 1);
  Invalidate();
}

void ButtonGrid::select(int index) {
  selected_ = index;
  Invalidate();
}

/// Return the place of a button.
CRect ButtonGrid::rect_of(int index) const {
  CRect area;
  GetClientRect(&area);
  const int rows = (static_cast<int>(buttons_.size()) + columns_ - 1) / columns_;
  const int row = index / columns_, column = index % columns_;
  return {area.Width() * column / columns_, area.Height() * row / rows, area.Width() * (column + 1) / columns_,
          area.Height() * (row + 1) / rows};
}

AccessibleItem ButtonGrid::accessible_item(int index) const {
  return {AccessibleItem::Role::Button, window_to_utf8(button_text(buttons_[static_cast<std::size_t>(index)])), {},
          rect_of(index), index == selected_item(), true};
}

/// Do what a click does.
void ButtonGrid::press_accessible(int index) {
  if (selects_) {
    select(index);
  }
  if (on_click_) {
    on_click_(index);
  }
}

void ButtonGrid::OnPaint() {
  CPaintDC dc(this);
  CRect area;
  GetClientRect(&area);
  dc.FillSolidRect(&area, GetSysColor(COLOR_BTNFACE));
  CFont* const old_font = dc.SelectObject(&program_font());
  dc.SetBkMode(TRANSPARENT);
  for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
    const ActionButton& button = buttons_[static_cast<std::size_t>(i)];
    CRect rect = rect_of(i);
    rect.DeflateRect(1, 1);
    const bool down = i == pressed_ || (selects_ && i == selected_);
    dc.DrawFrameControl(&rect, DFC_BUTTON, DFCS_BUTTONPUSH | (down ? DFCS_PUSHED : 0));
    rect.DeflateRect(3, 2);
    // The user selected the colors in Windows for a good reason.
    const bool own_color = button.color.has_value() && !high_contrast();
    if (own_color) {
      const std::uint32_t color = *button.color;
      dc.FillSolidRect(&rect, RGB(color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff));
    }
    dc.SetTextColor(own_color ? text_color_on(*button.color) : GetSysColor(COLOR_BTNTEXT));
    const CString text = button_text(button);
    // Put the text in the middle. It can need two lines.
    CRect needs = rect;
    dc.DrawText(text, &needs, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    rect.top += std::max(0, (rect.Height() - needs.Height()) / 2);
    if (down) {
      rect.OffsetRect(1, 1);
    }
    dc.DrawText(text, &rect, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
  }
  dc.SelectObject(old_font);
  paint_focus(dc);
}

void ButtonGrid::OnLButtonDown(UINT, CPoint point) {
  const int index = item_at(point);
  if (index < 0) {
    return;
  }
  if (takes_keys()) {
    SetFocus();
  }
  if (selects_) {
    press_accessible(index);
    return;
  }
  pressed_ = index;
  SetCapture();
  InvalidateRect(rect_of(index));
}

void ButtonGrid::OnLButtonUp(UINT, CPoint point) {
  const int pressed = std::exchange(pressed_, -1);
  if (GetCapture() == this) {
    ReleaseCapture();
  }
  if (pressed < 0) {
    return;
  }
  InvalidateRect(rect_of(pressed));
  if (item_at(point) == pressed && on_click_) {
    on_click_(pressed);
  }
}

void ButtonGrid::OnRButtonUp(UINT, CPoint point) {
  if (const int index = item_at(point); index >= 0 && on_help_) {
    on_help_(index);
  }
}

// ---------------------------------------------------------------------------
// KeypadWindow

BEGIN_MESSAGE_MAP(KeypadWindow, CWnd)
  ON_WM_MOUSEACTIVATE()
  ON_WM_CLOSE()
  ON_WM_NCLBUTTONDOWN()
END_MESSAGE_MAP()

void KeypadWindow::set_handlers(std::function<void(const Action&)> press, std::function<void(const Action&)> help) {
  on_press_ = std::move(press);
  on_help_ = std::move(help);
  const auto call = [this](const std::function<void(const Action&)>& handler, int index) {
    // The action can close the keypad.
    const Action action = keypad_.pads[pad_][static_cast<std::size_t>(index)].action;
    handler(action);
  };
  buttons_.set_click_handler([this, call](int index) { call(on_press_, index); });
  buttons_.set_help_handler([this, call](int index) { call(on_help_, index); });
  tabs_.set_click_handler([this](int index) { show_pad(index); });
}

void KeypadWindow::open(CWnd& owner, CPoint place, Keypad keypad) {
  if (is_open()) {
    DestroyWindow();
  }
  keypad_ = std::move(keypad);
  // The size of a button depends on the font of the dialogs.
  CClientDC dc(nullptr);
  CFont* const old_font = dc.SelectObject(&program_font());
  const CSize letter = dc.GetTextExtent(_T("0"), 1);
  dc.SelectObject(old_font);
  const int tab_height = letter.cy * 7 / 4;
  const CSize size(std::max(keypad_.columns * letter.cx * 11, 4 * letter.cx * 8),
                   tab_height + 2 + keypad_.rows * (letter.cy * 2 + 8));

  constexpr DWORD kStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU, kExtended = WS_EX_TOOLWINDOW;
  CRect window(CPoint(0, 0), size);
  AdjustWindowRectEx(&window, kStyle, FALSE, kExtended);
  window.OffsetRect(place - window.TopLeft());
  // Keep the keypad on the display.
  CRect display;
  SystemParametersInfo(SPI_GETWORKAREA, 0, &display, 0);
  window.OffsetRect(std::min<int>(0, display.right - window.right), std::min<int>(0, display.bottom - window.bottom));
  window.OffsetRect(std::max<int>(0, display.left - window.left), std::max<int>(0, display.top - window.top));
  if (!CreateEx(kExtended, plain_class(), tr("Keypad"), kStyle, window, &owner, 0)) {
    return;
  }
  const CRect tabs(0, 0, size.cx, tab_height), buttons(0, tab_height + 2, size.cx, size.cy);
  tabs_.Create(plain_class(), _T(""), WS_CHILD | WS_VISIBLE, tabs, this, 1);
  buttons_.Create(plain_class(), _T(""), WS_CHILD | WS_VISIBLE, buttons, this, 2);
  Keypad::Pad names;
  for (int i = 1; i <= Keypad::kPads; ++i) {
    names.push_back({"Pad " + std::to_string(i), {}, {}});
  }
  tabs_.show(std::move(names), Keypad::kPads);
  show_pad(pad_);
  ShowWindow(SW_SHOWNOACTIVATE);
}

/// Move or close the keypad. Windows gives the keyboard to a window that the
/// user moves, thus give it back to the session.
void KeypadWindow::OnNcLButtonDown(UINT hit, CPoint point) {
  CWnd::OnNcLButtonDown(hit, point);
  // The user can close the keypad in this function.
  if (is_open()) {
    GetOwner()->SetActiveWindow();
  }
}

/// Show one of the four pads.
void KeypadWindow::show_pad(int pad) {
  pad_ = pad;
  tabs_.select(pad);
  buttons_.show(keypad_.pads[pad], keypad_.columns);
}

}  // namespace openpcomm
