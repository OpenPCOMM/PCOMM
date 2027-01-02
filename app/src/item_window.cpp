// SPDX-License-Identifier: AGPL-3.0-only
#include "item_window.h"

#include <cstdlib>

#include "text.h"

namespace openpcomm {

bool replace_control(CWnd& window, CWnd& dialog, int id) {
  CWnd& old = *dialog.GetDlgItem(id);
  CRect place;
  old.GetWindowRect(&place);
  dialog.ScreenToClient(&place);
  const HWND before = ::GetWindow(old.m_hWnd, GW_HWNDPREV);
  old.DestroyWindow();
  const CString name = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW));
  if (!window.Create(name, _T(""), WS_CHILD | WS_VISIBLE | WS_TABSTOP, place, &dialog, static_cast<UINT>(id))) {
    return false;
  }
  ::SetWindowPos(window.m_hWnd, before == nullptr ? HWND_TOP : before, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  return true;
}

BEGIN_MESSAGE_MAP(ItemWindow, CWnd)
  ON_WM_ERASEBKGND()
  ON_WM_GETDLGCODE()
  ON_WM_KEYDOWN()
  ON_WM_SETFOCUS()
  ON_WM_KILLFOCUS()
END_MESSAGE_MAP()

/// The name is the text of the label before the window, as for the controls
/// of Windows.
std::string ItemWindow::accessible_name() const {
  const HWND label = ::GetWindow(m_hWnd, GW_HWNDPREV);
  CString text;
  if (label != nullptr) {
    const int length = ::GetWindowTextLength(label);
    ::GetWindowText(label, text.GetBuffer(length), length + 1);
    text.ReleaseBuffer();
  }
  text.Remove(_T('&'));
  return window_to_utf8(text);
}

int ItemWindow::item_at(CPoint point) const {
  for (int i = 0; i < accessible_count(); ++i) {
    if (accessible_item(i).place.PtInRect(point)) {
      return i;
    }
  }
  return -1;
}

void ItemWindow::paint_focus(CDC& dc) const {
  if (::GetFocus() == m_hWnd && selected_item() >= 0) {
    CRect place = accessible_item(selected_item()).place;
    place.DeflateRect(3, 3);
    dc.SetTextColor(::GetSysColor(COLOR_BTNTEXT));
    dc.SetBkColor(::GetSysColor(COLOR_BTNFACE));
    dc.DrawFocusRect(&place);
  }
}

/// Return the nearest part on one side of the selected part, or -1.
/// @param direction  One of the two sizes is 1 or -1, and the other is 0.
int ItemWindow::neighbor(CSize direction) const {
  const int count = accessible_count();
  if (selected_item() < 0) {
    return count > 0 ? 0 : -1;
  }
  const CPoint from = accessible_item(selected_item()).place.CenterPoint();
  int best = -1, distance = 0;
  for (int i = 0; i < count; ++i) {
    const AccessibleItem item = accessible_item(i);
    const CSize way = item.place.CenterPoint() - from;
    const int along = way.cx * direction.cx + way.cy * direction.cy;
    const int across = std::abs(way.cx * direction.cy) + std::abs(way.cy * direction.cx);
    // A part of the same row or column is better than one that is nearer.
    const int cost = along + 3 * across;
    const bool same_line = direction.cx == 0 || across < item.place.Height();
    if (along > 0 && item.enabled && same_line && (best < 0 || cost < distance)) {
      best = i;
      distance = cost;
    }
  }
  return best;
}

void ItemWindow::OnKeyDown(UINT key, UINT repeat, UINT flags) {
  CSize direction;
  switch (key) {
    case VK_LEFT: direction = {-1, 0}; break;
    case VK_RIGHT: direction = {1, 0}; break;
    case VK_UP: direction = {0, -1}; break;
    case VK_DOWN: direction = {0, 1}; break;
    default: CWnd::OnKeyDown(key, repeat, flags); return;
  }
  if (const int next = neighbor(direction); next >= 0) {
    select_item(next);
    tell_focus(*this, next);
  }
}

void ItemWindow::OnSetFocus(CWnd* old) {
  CWnd::OnSetFocus(old);
  Invalidate();
  if (selected_item() >= 0) {
    tell_focus(*this, selected_item());
  }
}

void ItemWindow::OnKillFocus(CWnd* next) {
  CWnd::OnKillFocus(next);
  Invalidate();
}

}  // namespace openpcomm
