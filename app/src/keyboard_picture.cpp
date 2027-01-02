// SPDX-License-Identifier: AGPL-3.0-only
#include "keyboard_picture.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "high_contrast.h"
#include "language.h"
#include "text.h"

namespace openpcomm {

namespace {

constexpr int kColumns = 90, kRows = 6;

/// Short names, because the keys in the picture are small.
constexpr std::pair<std::uint8_t, const TCHAR*> kShortNames[] = {
    {15, _T("Back")}, {45, _T("\\")},  {58, _T("Ctrl")}, {64, _T("Ctrl")}, {75, _T("Ins")}, {76, _T("Del")},
    {80, _T("Hm")},   {85, _T("PU")},  {86, _T("PD")},   {83, _T("Up")},   {84, _T("Dn")},  {79, _T("Lt")},
    {89, _T("Rt")},   {91, _T("Hm")},  {96, _T("Up")},   {101, _T("PU")},  {92, _T("Lt")},  {97, _T("Ctr")},
    {102, _T("Rt")},  {93, _T("End")}, {98, _T("Dn")},   {103, _T("PD")},  {99, _T("Ins")}, {104, _T("Del")},
    {95, _T("/")},    {100, _T("*")},  {105, _T("-")},   {106, _T("+")},   {108, _T("Ent")}, {126, _T("Pse")},
    // The user cannot change these keys.
    {30, _T("Caps")}, {44, _T("Shift")}, {57, _T("Shift")}, {60, _T("Alt")}, {62, _T("Alt")}, {90, _T("Num")},
    {124, _T("Prt")}, {125, _T("Scr")},
};

/// Return the name of a key for the picture.
CString short_name(std::uint8_t position) {
  if ((position & position::kNumLock) != 0) {
    return to_window(key_name(position)).Right(1);
  }
  const auto found = std::ranges::find(kShortNames, position, &std::pair<std::uint8_t, const TCHAR*>::first);
  return found == std::end(kShortNames) ? to_window(key_name(position)) : CString(found->second);
}

}  // namespace

BEGIN_MESSAGE_MAP(KeyboardPicture, ItemWindow)
  ON_WM_PAINT()
  ON_WM_LBUTTONDOWN()
END_MESSAGE_MAP()

/// Return the places of all keys.
const std::vector<KeyboardPicture::Cap>& KeyboardPicture::caps() const {
  static const std::vector<Cap> caps = [] {
    std::vector<Cap> out;
    /// Add keys that are beside each other and have numbers that follow.
    const auto add = [&out](int row, int left, int first, int count) {
      for (int i = 0; i < count; ++i) {
        out.push_back({static_cast<std::uint8_t>(first + i), left + 4 * i, row, 4, 1});
      }
    };
    // The function keys.
    add(0, 0, 110, 1);
    add(0, 8, 112, 4);
    add(0, 26, 116, 4);
    add(0, 44, 120, 4);
    add(0, 61, 124, 3);
    // The characters. The keys at the two ends of a row are wider.
    add(1, 0, 1, 13);
    add(2, 6, 17, 12);
    add(3, 7, 31, 11);
    add(4, 9, 46, 10);
    out.insert(out.end(), {{15, 52, 1, 8, 1}, {16, 0, 2, 6, 1}, {29, 54, 2, 6, 1}, {30, 0, 3, 7, 1}, {43, 51, 3, 9, 1},
                           {44, 0, 4, 9, 1}, {57, 49, 4, 11, 1}, {58, 0, 5, 6, 1}, {60, 9, 5, 6, 1}, {61, 15, 5, 30, 1},
                           {62, 45, 5, 6, 1}, {64, 54, 5, 6, 1}});
    // The editing keys and the numeric keypad have their numbers from the
    // top to the bottom.
    for (int column = 0; column < 3; ++column) {
      const auto first = static_cast<std::uint8_t>(75 + 5 * column);
      out.push_back({first, 61 + 4 * column, 1, 4, 1});
      out.push_back({static_cast<std::uint8_t>(first + 1), 61 + 4 * column, 2, 4, 1});
    }
    add(4, 65, 83, 1);
    add(5, 61, 79, 1);
    add(5, 65, 84, 1);
    add(5, 69, 89, 1);
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 3; ++column) {
        out.push_back({static_cast<std::uint8_t>(90 + 5 * column + row), 74 + 4 * column, 1 + row, 4, 1});
      }
    }
    out.insert(out.end(), {{99, 74, 5, 8, 1}, {104, 82, 5, 4, 1}, {105, 86, 1, 4, 1}, {106, 86, 2, 4, 2}, {108, 86, 4, 4, 2}});
    return out;
  }();
  return caps;
}

bool KeyboardPicture::replace(CWnd& dialog, int id, std::function<bool(std::uint8_t)> changed) {
  changed_ = std::move(changed);
  return replace_control(*this, dialog, id);
}

/// Return the number of a key with the state of Num Lock.
std::uint8_t KeyboardPicture::with_num_lock(std::uint8_t position) const {
  const auto digit = static_cast<std::uint8_t>(position | position::kNumLock);
  return num_lock_ && !key_name(digit).empty() ? digit : position;
}

void KeyboardPicture::set_num_lock(bool on) {
  num_lock_ = on;
  selected_ = with_num_lock(static_cast<std::uint8_t>(selected_ & ~position::kNumLock));
  Invalidate();
}

/// Return the place of a key in the window.
CRect KeyboardPicture::rect_of(const Cap& cap) const {
  CRect client;
  GetClientRect(&client);
  const int width = client.Width() - 1, height = client.Height() - 1;
  return {cap.left * width / kColumns, cap.row * height / kRows, (cap.left + cap.width) * width / kColumns - 1,
          (cap.row + cap.rows) * height / kRows - 1};
}

void KeyboardPicture::OnPaint() {
  CPaintDC window(this);
  CRect client;
  GetClientRect(&client);
  // Paint in memory first, thus the picture does not flash.
  CDC dc;
  CBitmap bitmap;
  dc.CreateCompatibleDC(&window);
  bitmap.CreateCompatibleBitmap(&window, client.Width(), client.Height());
  CBitmap* old_bitmap = dc.SelectObject(&bitmap);
  CFont* old_font = dc.SelectObject(GetParent()->GetFont());
  dc.FillSolidRect(&client, ::GetSysColor(COLOR_BTNFACE));
  dc.SetBkMode(TRANSPARENT);
  for (const Cap& cap : caps()) {
    CRect rect = rect_of(cap);
    const std::uint8_t position = with_num_lock(cap.position);
    const bool selected = position == selected_;
    dc.DrawFrameControl(&rect, DFC_BUTTON, DFCS_BUTTONPUSH | (selected ? DFCS_PUSHED | DFCS_CHECKED : 0));
    const COLORREF color = key_name(position).empty() ? ::GetSysColor(COLOR_GRAYTEXT)
                           : changed_(position)       ? mark_color()
                                                      : ::GetSysColor(COLOR_BTNTEXT);
    dc.SetTextColor(color);
    dc.DrawText(short_name(position), &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  }
  paint_focus(dc);
  window.BitBlt(0, 0, client.Width(), client.Height(), &dc, 0, 0, SRCCOPY);
  dc.SelectObject(old_font);
  dc.SelectObject(old_bitmap);
}

AccessibleItem KeyboardPicture::accessible_item(int index) const {
  const Cap& cap = caps()[static_cast<std::size_t>(index)];
  const std::uint8_t position = with_num_lock(cap.position);
  const std::string name = key_name(position);
  const bool enabled = !name.empty();
  return {AccessibleItem::Role::Button,
          enabled ? window_to_utf8(to_window(name)) : window_to_utf8(short_name(position)),
          enabled && changed_(position) ? window_to_utf8(tr("(changed)")) : std::string(),
          rect_of(cap),
          position == selected_,
          enabled};
}

int KeyboardPicture::selected_item() const {
  const auto found =
      std::ranges::find_if(caps(), [this](const Cap& cap) { return with_num_lock(cap.position) == selected_; });
  return found == caps().end() ? -1 : static_cast<int>(found - caps().begin());
}

void KeyboardPicture::select_item(int index) {
  const std::uint8_t position = with_num_lock(caps()[static_cast<std::size_t>(index)].position);
  if (!key_name(position).empty()) {
    selected_ = position;
    Invalidate();
    GetParent()->SendMessage(WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(), BN_CLICKED), reinterpret_cast<LPARAM>(m_hWnd));
  }
}

void KeyboardPicture::OnLButtonDown(UINT, CPoint point) {
  SetFocus();
  if (const int index = item_at(point); index >= 0) {
    select_item(index);
  }
}

}  // namespace openpcomm
