// SPDX-License-Identifier: AGPL-3.0-only
#include "terminal_view.h"

#include <algorithm>
#include <utility>

#include "key_map.h"
#include "openpcomm/vt_keyboard.h"
#include "symbols.h"
#include "text.h"

namespace openpcomm {

namespace {

constexpr UINT_PTR kBlinkTimer = 1;
constexpr UINT kBlinkTime = 500;  // Milliseconds.
constexpr int kMinFontHeight = 4;
constexpr UINT kExtended = 0x0100;  // A flag of the keys at the right side.

/// Return the OIA text for a locked keyboard.
const char* inhibit_text(Inhibit inhibit) {
  switch (inhibit) {
    case Inhibit::None: return "";
    case Inhibit::NotConnected: return "X  Not connected";
    case Inhibit::Wait: return "X  Wait";
    case Inhibit::System: return "X  System";
    case Inhibit::ProtectedField: return "X  Protected field";
    case Inhibit::NumericOnly: return "X  Numbers only";
    case Inhibit::FieldFull: return "X  Field is full";
    case Inhibit::NotSupported: return "X  No function";
    case Inhibit::Hold: return "X  Hold";
    case Inhibit::OperatorError: return "X  Error ";
  }
  return "";
}

/// Paint a picture in a cell. A row of large characters shows one half of it.
/// @param line   The size of the row.
/// @param cell   The rectangle of the cell.
/// @param paint  The function that paints. It gets the rectangle of the full
///               picture.
template <typename Paint>
void paint_picture(CDC& dc, LineSize line, const CRect& cell, Paint paint) {
  CRect whole = cell;
  if (line == LineSize::DoubleTop) {
    whole.bottom += cell.Height();
  } else if (line == LineSize::DoubleBottom) {
    whole.top -= cell.Height();
  } else {
    paint(cell);
    return;
  }
  const int saved = dc.SaveDC();
  dc.IntersectClipRect(&cell);
  paint(whole);
  dc.RestoreDC(saved);
}

}  // namespace

BEGIN_MESSAGE_MAP(TerminalView, CWnd)
  ON_WM_PAINT()
  ON_WM_ERASEBKGND()
  ON_WM_SIZE()
  ON_WM_TIMER()
  ON_WM_SETFOCUS()
  ON_WM_KILLFOCUS()
  ON_WM_KEYDOWN()
  ON_WM_KEYUP()
  ON_WM_SYSKEYDOWN()
  ON_WM_CHAR()
  ON_WM_LBUTTONDOWN()
  ON_WM_LBUTTONUP()
  ON_WM_LBUTTONDBLCLK()
  ON_WM_RBUTTONDOWN()
  ON_WM_RBUTTONUP()
  ON_WM_RBUTTONDBLCLK()
  ON_WM_MBUTTONDOWN()
  ON_WM_MBUTTONUP()
  ON_WM_MBUTTONDBLCLK()
  ON_WM_MOUSEWHEEL()
  ON_WM_VSCROLL()
  ON_WM_GETDLGCODE()
END_MESSAGE_MAP()

BOOL TerminalView::create(CWnd* parent, UINT id) {
  const CString name = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW));
  if (!CreateEx(WS_EX_CLIENTEDGE, name, nullptr, WS_CHILD | WS_VISIBLE, CRect(0, 0, 0, 0), parent, id)) {
    return FALSE;
  }
  SetTimer(kBlinkTimer, kBlinkTime, nullptr);
  return TRUE;
}

void TerminalView::set_session(Session* session) {
  session_ = session;
  image_.clear();
  // Only a VT session keeps old rows.
  scroll_bar_ = {-1, -1};
  ShowScrollBar(SB_VERT, keyboard() == KeyboardType::KeyboardVt);
  select_font();
  refresh();
}

void TerminalView::set_appearance(const Appearance& appearance) {
  appearance_ = appearance;
  cursor_hidden_ = false;
  select_font();
  Invalidate();
}

// ---------------------------------------------------------------------------
// The font and the place of the cells

/// Make a font and measure its cell.
/// @param height  The height of a cell in pixels.
void TerminalView::make_font(int height) {
  font_.DeleteObject();
  other_fonts_.clear();
  font_.CreateFont(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                   CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, to_window(appearance_.font));
  CClientDC dc(this);
  CFont* old = dc.SelectObject(&font_);
  TEXTMETRIC metrics;
  dc.GetTextMetrics(&metrics);
  dc.SelectObject(old);
  cell_ = CSize(std::max<int>(metrics.tmAveCharWidth, 1), std::max<int>(metrics.tmHeight, 1));
  ascent_ = metrics.tmAscent;
}

/// Return the font for the look of a cell.
/// @param cell  The cell. Only its style and the size of its line are important.
CFont& TerminalView::font_for(const DisplayCell& cell) {
  const bool tall = cell.line == LineSize::DoubleTop || cell.line == LineSize::DoubleBottom;
  const bool wide = cell.line != LineSize::Normal;
  const int style = cell.bold | cell.italic << 1 | wide << 2 | tall << 3;
  if (style == 0) {
    return font_;
  }
  CFont& font = other_fonts_[style];
  if (font.GetSafeHandle() == nullptr) {
    LOGFONT description{};
    font_.GetLogFont(&description);
    description.lfWeight = cell.bold ? FW_BOLD : FW_NORMAL;
    description.lfItalic = cell.italic;
    description.lfHeight = tall ? 2 * cell_.cy : cell_.cy;
    description.lfWidth = wide ? 2 * cell_.cx : cell_.cx;
    font.CreateFontIndirect(&description);
  }
  return font;
}

/// Select the font for the size of the window.
void TerminalView::select_font() {
  if (GetSafeHwnd() == nullptr || session_ == nullptr) {
    return;
  }
  if (!appearance_.automatic_font) {
    make_font(appearance_.font_height);
  } else {
    CRect client;
    GetClientRect(&client);
    const int columns = session_->screen().columns();
    const int rows = session_->screen().rows() + 1;  // The OIA is one more row.
    const auto too_wide = [&] { return cell_.cx * columns > client.Width(); };
    int height = std::max<int>(client.Height() / rows, kMinFontHeight);
    make_font(height);
    if (too_wide()) {
      // Start near the correct height, because each font takes time.
      height = std::max<int>(MulDiv(height, client.Width(), cell_.cx * columns) + 1, kMinFontHeight);
      make_font(height);
    }
    while (height > kMinFontHeight && (too_wide() || cell_.cy * rows > client.Height())) {
      make_font(--height);
    }
  }
  place_cells();
}

/// Put the screen in the center of the window.
void TerminalView::place_cells() {
  CRect client;
  GetClientRect(&client);
  const Screen& screen = session_->screen();
  origin_.x = std::max<int>((client.Width() - cell_.cx * screen.columns()) / 2, 0);
  origin_.y = std::max<int>((client.Height() - cell_.cy * (screen.rows() + 1)) / 2, 0);
  overlay_shown_ = false;
  Invalidate();
}

CSize TerminalView::ideal_size() const {
  const Screen& screen = session_->screen();
  CRect rect(0, 0, cell_.cx * screen.columns(), cell_.cy * (screen.rows() + 1) + 2);
  ::AdjustWindowRectEx(&rect, GetStyle(), FALSE, GetExStyle());
  if (keyboard() == KeyboardType::KeyboardVt) {
    rect.right += GetSystemMetrics(SM_CXVSCROLL);
  }
  return rect.Size();
}

/// Return the rectangle of cells side by side. In a row with a double width,
/// each cell uses two places, and the cells after the last place are empty.
CRect TerminalView::cell_rect(int row, int column, int length) const {
  if (image_.columns() > 0 && image_.at(row, 0).line != LineSize::Normal) {
    const int end = std::min((column + length) * 2, image_.columns());
    column = std::min(column * 2, end);
    length = end - column;
  }
  const CPoint corner(origin_.x + column * cell_.cx, origin_.y + row * cell_.cy);
  return {corner, CSize(length * cell_.cx, cell_.cy)};
}

int TerminalView::oia_top() const { return origin_.y + image_.rows() * cell_.cy; }

COLORREF TerminalView::color(Color value) const {
  const std::uint32_t rgb = to_rgb(value, appearance_.colors);
  return RGB(rgb >> 16 & 0xff, rgb >> 8 & 0xff, rgb & 0xff);
}

// ---------------------------------------------------------------------------
// Painting

void TerminalView::refresh() {
  if (session_ == nullptr || GetSafeHwnd() == nullptr) {
    return;
  }
  const Screen& screen = session_->screen();
  const bool resized = screen.rows() != image_.rows() || screen.columns() != image_.columns();
  const auto runs = image_.update(screen);
  if (session_->take_alarm()) {
    MessageBeep(MB_OK);
  }
  const OperatorInfo info = session_->info();
  const bool info_changed = info != info_;
  info_ = info;
  show_scroll_bar();
  if (resized) {
    select_font();
    return;
  }
  const CPoint cursor(screen.cursor() % screen.columns(), screen.cursor() / screen.columns());
  if (runs.empty() && !info_changed && cursor == overlay_ && screen.cursor_visible() == overlay_has_cursor_) {
    return;
  }
  CClientDC dc(this);
  hide_overlay(dc);
  for (const CellRun& run : runs) {
    paint_cells(dc, run.row, run.column, run.length);
  }
  if (info_changed) {
    paint_oia(dc);
  }
  cursor_hidden_ = false;
  show_overlay(dc);
}

void TerminalView::OnPaint() {
  // Remove the cursor from the full window first. Else the part that is not
  // in the paint area keeps it.
  {
    CClientDC dc(this);
    hide_overlay(dc);
  }
  {
    CPaintDC dc(this);
    paint_all(dc, CRect(dc.m_ps.rcPaint));
  }
  CClientDC dc(this);
  show_overlay(dc);
}

/// Paint the cells, the OIA and the borders in an area.
void TerminalView::paint_all(CDC& dc, const CRect& area) {
  CRect client;
  GetClientRect(&client);
  const CRect screen(origin_, CSize(image_.columns() * cell_.cx, image_.rows() * cell_.cy));
  const COLORREF background = color(Color::Neutral);
  dc.FillSolidRect(0, 0, client.right, screen.top, background);
  dc.FillSolidRect(0, screen.top, screen.left, screen.Height(), background);
  dc.FillSolidRect(screen.right, screen.top, client.right - screen.right, screen.Height(), background);
  dc.FillSolidRect(0, screen.bottom, client.right, client.bottom - screen.bottom, background);

  const int first = std::max<int>((area.left - screen.left) / cell_.cx, 0);
  const int last = std::min<int>((area.right - screen.left + cell_.cx - 1) / cell_.cx, image_.columns());
  for (int row = 0; row < image_.rows(); ++row) {
    const int top = screen.top + row * cell_.cy;
    if (top < area.bottom && top + cell_.cy > area.top && first < last) {
      const int scale = image_.at(row, 0).line == LineSize::Normal ? 1 : 2;
      paint_cells(dc, row, first / scale, (last + scale - 1) / scale - first / scale);
    }
  }
  paint_oia(dc);
}

/// Paint characters with the same look.
/// @param dc    The device context. Its colors are set.
/// @param look  The look of the cells.
/// @param rect  The rectangle of the cells.
/// @param text  The characters in UTF-16, one for each cell.
void TerminalView::paint_text(CDC& dc, const DisplayCell& look, const CRect& rect, const std::vector<wchar_t>& text) {
  // The widths keep each character in its cell, also if the font uses a
  // different font for a character.
  const int width = (look.line == LineSize::Normal ? cell_.cx : 2 * cell_.cx) * (look.wide ? 2 : 1);
  std::vector<INT> widths(text.size(), width);
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] >= 0xdc00 && text[i] <= 0xdfff) {
      widths[i] = 0;  // The second half of a character has no cell.
    }
  }
  // The second row of large characters shows their lower half.
  const int top = look.line == LineSize::DoubleBottom ? rect.top - cell_.cy : rect.top;
  dc.SelectObject(&font_for(look));
  ::ExtTextOutW(dc, rect.left, top, ETO_OPAQUE | ETO_CLIPPED, &rect, text.data(), static_cast<UINT>(text.size()),
                widths.data());
}

/// Paint a character that has a bitmap from the screen.
/// @param cell  The rectangle of the character. The bitmap fills it.
void TerminalView::paint_bitmap(CDC& dc, const CRect& cell, char32_t character, COLORREF foreground,
                                COLORREF background) {
  const Screen& screen = session_->screen();
  const ScreenSize size = screen.bitmap_size(character);
  const auto quad = [](COLORREF c) { return RGBQUAD{GetBValue(c), GetGValue(c), GetRValue(c), 0}; };
  struct {
    BITMAPINFOHEADER header;
    RGBQUAD colors[2];
  } info{};
  info.header.biSize = sizeof info.header;
  info.header.biWidth = size.columns;
  info.header.biHeight = size.rows;
  info.header.biPlanes = 1;
  info.header.biBitCount = 1;
  info.colors[0] = quad(background);
  info.colors[1] = quad(foreground);
  // Each row has 32 bits, with the pixel at the left in the highest bit of
  // the first byte. The lowest row is the first one.
  std::vector<BYTE> bits(static_cast<std::size_t>(size.rows) * 4);
  for (int row = 0; row < size.rows; ++row) {
    const std::uint32_t pixels = screen.bitmap_row(character, size.rows - 1 - row) << (32 - size.columns);
    for (int i = 0; i < 4; ++i) {
      bits[row * 4 + i] = static_cast<BYTE>(pixels >> (24 - 8 * i));
    }
  }
  ::StretchDIBits(dc, cell.left, cell.top, cell.Width(), cell.Height(), 0, 0, size.columns, size.rows, bits.data(),
                  reinterpret_cast<const BITMAPINFO*>(&info), DIB_RGB_COLORS, SRCCOPY);
}

/// Paint cells side by side. Cells with the same look go in one call.
void TerminalView::paint_cells(CDC& dc, int row, int column, int length) {
  const LineSize line = image_.at(row, 0).line;
  const int shown = line == LineSize::Normal ? image_.columns() : (image_.columns() + 1) / 2;
  const int end = std::min(column + length, shown);
  if (column > 0 && image_.at(row, column - 1).wide) {
    --column;  // The character before also uses this cell.
  }
  CFont* old_font = dc.SelectObject(&font_);
  std::vector<wchar_t> text;
  const auto same_look = [](DisplayCell a, const DisplayCell& b) {
    a.character = b.character;
    return a == b;
  };
  while (column < end) {
    const DisplayCell& look = image_.at(row, column);
    const int start = column;
    text.clear();
    bool has_symbols = look.bitmap;
    // A wide character uses two cells. The second one is empty.
    const int step = look.wide ? 2 : 1;
    for (; column < end && same_look(look, image_.at(row, column)); column += step) {
      const char32_t character = image_.at(row, column).character;
      if (look.bitmap || is_symbol(character)) {
        has_symbols = true;
        text.push_back(L' ');
      } else if (character > 0xffff) {
        text.push_back(static_cast<wchar_t>(0xd7c0 + (character >> 10)));
        text.push_back(static_cast<wchar_t>(0xdc00 | (character & 0x3ff)));
      } else {
        text.push_back(static_cast<wchar_t>(character));
      }
    }
    has_blink_ = has_blink_ || look.blink;
    COLORREF foreground = color(look.foreground);
    COLORREF background = color(look.background);
    if (look.reverse) {
      std::swap(foreground, background);
    }
    if (look.blink && blink_hidden_) {
      foreground = background;
    }
    dc.SetTextColor(foreground);
    dc.SetBkColor(background);
    const CRect rect = cell_rect(row, start, column - start);
    paint_text(dc, look, rect, text);
    if (look.underline && line != LineSize::DoubleTop) {
      dc.FillSolidRect(rect.left, rect.top + std::min<int>(ascent_ + 1, cell_.cy - 1), rect.Width(), 1, foreground);
    }
    if (look.strike) {
      dc.FillSolidRect(rect.left, rect.top + cell_.cy / 2, rect.Width(), 1, foreground);
    }
    for (int at = start; (has_symbols || look.separator) && at < column; ++at) {
      const CRect cell = cell_rect(row, at);
      const char32_t character = image_.at(row, at).character;
      if (look.bitmap) {
        paint_picture(dc, line, cell, [&](const CRect& whole) {
          paint_bitmap(dc, whole, character, foreground, background);
        });
      } else if (is_symbol(character)) {
        paint_picture(dc, line, cell, [&](const CRect& whole) {
          paint_symbol(dc, whole, character, foreground, background);
        });
      }
      if (look.separator) {
        dc.FillSolidRect(cell.left, cell.bottom - cell_.cy / 4, 1, cell_.cy / 4, foreground);
      }
    }
  }
  dc.SelectObject(old_font);
}

/// Return the text of the OIA, without the cursor position.
std::string TerminalView::oia_text() const {
  std::string out;
  switch (info_.owner) {
    case OperatorInfo::Owner::None: out = "  "; break;
    case OperatorInfo::Owner::Text: out = "N "; break;
    case OperatorInfo::Owner::Application: out = info_.enhanced ? "EA" : "TA"; break;
    case OperatorInfo::Owner::ControlPoint: out = "ES"; break;
  }
  out += "     ";
  out += inhibit_text(info_.inhibit);
  if (info_.inhibit == Inhibit::OperatorError && info_.error_code != 0) {
    out += std::to_string(info_.error_code);
  }
  out.resize(std::max<std::size_t>(out.size() + 2, 32), ' ');
  out += info_.insert ? "Insert  " : "        ";
  if (session_ != nullptr && session_->keyboard() == KeyboardType::Keyboard5250) {
    out += info_.message_waiting ? "Message  " : "         ";
    out += info_.system_request ? "SysReq  " : "        ";
  }
  if (info_.compose) {
    out += "Compose  ";
  }
  if (info_.scrolled != 0) {
    out += "History " + std::to_string(info_.scrolled) + "  ";
  }
  return out + info_.lu_name;
}

/// Paint the operator information area.
void TerminalView::paint_oia(CDC& dc) {
  CRect client;
  GetClientRect(&client);
  const CRect row(origin_.x, oia_top() + 1, origin_.x + image_.columns() * cell_.cx, oia_top() + 1 + cell_.cy);
  CFont* old_font = dc.SelectObject(&font_);
  dc.FillSolidRect(origin_.x, oia_top(), row.Width(), 1, color(Color::Blue));
  dc.SetTextColor(color(Color::Turquoise));
  dc.SetBkColor(color(Color::Neutral));
  CString text = to_window(oia_text());
  dc.ExtTextOut(row.left, row.top, ETO_OPAQUE | ETO_CLIPPED, &row, text, nullptr);
  text.Format(_T("%02d/%03d"), info_.row, info_.column);
  dc.SetTextAlign(TA_RIGHT | TA_TOP);
  dc.ExtTextOut(row.right - cell_.cx, row.top, 0, nullptr, text, nullptr);
  dc.SetTextAlign(TA_LEFT | TA_TOP);
  dc.SelectObject(old_font);
}

// ---------------------------------------------------------------------------
// The cursor and the rule lines

/// Change the colors under the cursor and the rule lines. A second call
/// gives the old colors back.
void TerminalView::invert_overlay(CDC& dc) {
  const CRect cell = cell_rect(overlay_.y, overlay_.x);
  const auto invert = [&dc](int x, int y, int width, int height) { dc.PatBlt(x, y, width, height, DSTINVERT); };
  if (!cursor_hidden_ && overlay_has_cursor_) {
    int height = cell.Height();
    switch (appearance_.cursor) {
      case CursorShape::Underline: height = std::max(height / 8, 2); break;
      case CursorShape::HalfBlock: height /= 2; break;
      case CursorShape::Block: break;
    }
    invert(cell.left, cell.bottom - height, cell.Width(), height);
  }
  const int width = image_.columns() * cell_.cx, height = image_.rows() * cell_.cy;
  const RuleLines rule = appearance_.rule_lines;
  if (rule == RuleLines::Horizontal || rule == RuleLines::Cross) {
    invert(origin_.x, cell.bottom - 1, width, 1);
  }
  if (rule == RuleLines::Vertical || rule == RuleLines::Cross) {
    invert(cell.left, origin_.y, 1, height);
  }
}

void TerminalView::show_overlay(CDC& dc) {
  if (!overlay_shown_ && session_ != nullptr && image_.columns() > 0) {
    const Screen& screen = session_->screen();
    overlay_ = CPoint(screen.cursor() % screen.columns(), screen.cursor() / screen.columns());
    overlay_has_cursor_ = screen.cursor_visible();
    invert_overlay(dc);
    overlay_shown_ = true;
  }
}

void TerminalView::hide_overlay(CDC& dc) {
  if (overlay_shown_) {
    invert_overlay(dc);
    overlay_shown_ = false;
  }
}

void TerminalView::OnTimer(UINT_PTR id) {
  if (id != kBlinkTimer) {
    CWnd::OnTimer(id);
    return;
  }
  CClientDC dc(this);
  hide_overlay(dc);
  // The cursor blinks only in the window that gets the keys.
  cursor_hidden_ = appearance_.cursor_blink && GetFocus() == this && !cursor_hidden_;
  if (has_blink_) {
    blink_hidden_ = !blink_hidden_;
    has_blink_ = false;  // paint_cells() sets it again.
    for (int row = 0; row < image_.rows(); ++row) {
      for (int column = 0; column < image_.columns(); ++column) {
        if (image_.at(row, column).blink) {
          paint_cells(dc, row, column, 1);
        }
      }
    }
  }
  show_overlay(dc);
}

// ---------------------------------------------------------------------------
// Events

void TerminalView::OnSize(UINT type, int width, int height) {
  CWnd::OnSize(type, width, height);
  if (width > 0 && height > 0 && session_ != nullptr) {
    if (appearance_.automatic_font) {
      select_font();
    } else {
      place_cells();
    }
  }
}

void TerminalView::OnSetFocus(CWnd* old) {
  CWnd::OnSetFocus(old);
  control_key_.reset();
}

void TerminalView::OnKillFocus(CWnd* next) {
  CWnd::OnKillFocus(next);
  control_key_.reset();
}

void TerminalView::press(Key key) {
  if (session_ != nullptr) {
    session_->key(key);
    if (on_input_) {
      on_input_();
    }
    refresh();
  }
}

/// Type a character in the session.
void TerminalView::type(char32_t character) {
  session_->type(character);
  if (on_input_) {
    on_input_();
  }
  refresh();
}

/// Do the function of a PC key.
/// @param key    The code of Windows.
/// @param flags  The flags of the message of Windows.
/// @return False if the key has no function.
bool TerminalView::handle_key(UINT key, UINT flags) {
  const Modifiers modifiers = Modifiers::now();
  if (keyboard() == KeyboardType::KeyboardVt && modifiers == Modifiers{.control = true} &&
      (key == VK_SPACE || (key >= '2' && key <= '8'))) {
    // Windows makes no control characters for these keys.
    type(*vt_control(key));
    return true;
  }
  if (keyboard() == KeyboardType::KeyboardVt && modifiers == Modifiers{.shift = true} &&
      (key == VK_PRIOR || key == VK_NEXT)) {
    // One row of the last page stays on the screen.
    const int page = session_->screen().rows() - 1;
    scroll(key == VK_PRIOR ? page : -page);
    return true;
  }
  const bool keypad = key == VK_RETURN && (flags & kExtended) != 0;
  const auto found = find_key(keypad ? kKeypadReturn : key, modifiers, keyboard());
  if (found) {
    press(*found);
  }
  return found.has_value();
}

void TerminalView::OnKeyDown(UINT key, UINT repeat, UINT flags) {
  constexpr UINT kWasDown = 0x4000;
  if (key == VK_CONTROL) {
    // A Ctrl key has its own function if the user presses no other key at
    // the same time.
    if ((flags & kWasDown) == 0) {
      control_key_ = control_key((flags & kExtended) != 0, keyboard());
    }
    return;
  }
  control_key_.reset();
  skip_character_ = handle_key(key, flags);
  if (!skip_character_) {
    CWnd::OnKeyDown(key, repeat, flags);
  }
}

void TerminalView::OnKeyUp(UINT key, UINT repeat, UINT flags) {
  if (key == VK_CONTROL && control_key_) {
    press(*std::exchange(control_key_, std::nullopt));
    return;
  }
  CWnd::OnKeyUp(key, repeat, flags);
}

void TerminalView::OnSysKeyDown(UINT key, UINT repeat, UINT flags) {
  // Windows sends F10 and the Alt keys here.
  control_key_.reset();
  skip_character_ = handle_key(key, flags);
  if (!skip_character_) {
    CWnd::OnSysKeyDown(key, repeat, flags);
  }
}

void TerminalView::OnChar(UINT character, UINT, UINT) {
  // Windows sends a character also for keys with a function, for example for
  // the + key of the numeric keypad.
  // Only a VT host gets the control characters, for example for Ctrl+C.
  const bool control = character < 0x20 || character == 0x7f;
  if (std::exchange(skip_character_, false) || session_ == nullptr ||
      (control && keyboard() != KeyboardType::KeyboardVt)) {
    return;
  }
#ifdef UNICODE
  const wchar_t wide = static_cast<wchar_t>(character);
#else
  const char narrow = static_cast<char>(character);
  wchar_t wide = 0;
  MultiByteToWideChar(CP_ACP, 0, &narrow, 1, &wide, 1);
#endif
  type(wide);
}

KeyboardType TerminalView::keyboard() const {
  return session_ == nullptr ? KeyboardType::Keyboard3270 : session_->keyboard();
}

/// Return the position of the cell that is the nearest to a point.
/// @param point  The place in the window.
int TerminalView::position_at(CPoint point) const {
  const int row = std::clamp<int>((point.y - origin_.y) / cell_.cy, 0, image_.rows() - 1);
  const int width = image_.at(row, 0).line == LineSize::Normal ? cell_.cx : 2 * cell_.cx;
  const int column = std::clamp<int>((point.x - origin_.x) / width, 0, image_.columns() - 1);
  return row * image_.columns() + column;
}

/// Send an event of the mouse to the session.
/// @param button  The button.
/// @param action  What the user did with it.
/// @param flags   The keys that are down.
/// @param point   The place in the window.
void TerminalView::send_mouse(MouseEvent::Button button, MouseEvent::Action action, UINT flags, CPoint point) {
  const bool release = action == MouseEvent::Action::Release;
  if (!release) {
    SetFocus();
  } else if (GetCapture() == this) {
    ReleaseCapture();
  }
  const CRect screen(origin_, CSize(image_.columns() * cell_.cx, image_.rows() * cell_.cy));
  if (session_ == nullptr || screen.IsRectEmpty() || (!release && !screen.PtInRect(point))) {
    return;
  }
  if (!release) {
    SetCapture();  // Thus the release comes here also from a different window.
  }
  session_->mouse({button, action, (flags & MK_SHIFT) != 0, position_at(point)});
  if (on_input_) {
    on_input_();
  }
  refresh();
}

// ---------------------------------------------------------------------------
// The old rows

/// Show older or newer rows.
/// @param rows  A positive number shows older rows.
void TerminalView::scroll(int rows) {
  if (session_ != nullptr) {
    session_->scroll(rows);
    refresh();
  }
}

/// Show the number of old rows and the place of the view.
void TerminalView::show_scroll_bar() {
  const int history = session_->history();
  const std::pair<int, int> values(history, history - info_.scrolled);
  if (keyboard() != KeyboardType::KeyboardVt || values == scroll_bar_) {
    return;
  }
  scroll_bar_ = values;
  const int page = session_->screen().rows();
  SCROLLINFO info{};
  info.cbSize = sizeof info;
  info.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
  info.nMax = history + page - 1;
  info.nPage = static_cast<UINT>(page);
  info.nPos = values.second;
  SetScrollInfo(SB_VERT, &info);
}

void TerminalView::OnVScroll(UINT code, UINT, CScrollBar*) {
  if (session_ == nullptr) {
    return;
  }
  const int page = session_->screen().rows() - 1;
  switch (code) {
    case SB_LINEUP: scroll(1); break;
    case SB_LINEDOWN: scroll(-1); break;
    case SB_PAGEUP: scroll(page); break;
    case SB_PAGEDOWN: scroll(-page); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
      // The place in the message has only 16 bits.
      SCROLLINFO info{};
      GetScrollInfo(SB_VERT, &info, SIF_TRACKPOS);
      scroll(session_->history() - info_.scrolled - info.nTrackPos);
      break;
    }
    default: break;
  }
}

BOOL TerminalView::OnMouseWheel(UINT flags, short delta, CPoint point) {
  if (keyboard() != KeyboardType::KeyboardVt) {
    return CWnd::OnMouseWheel(flags, delta, point);
  }
  ScreenToClient(&point);
  const auto button = delta > 0 ? MouseEvent::Button::WheelUp : MouseEvent::Button::WheelDown;
  session_->mouse({button, MouseEvent::Action::Press, (flags & MK_SHIFT) != 0, position_at(point)});
  if (on_input_) {
    on_input_();
  }
  refresh();
  return TRUE;
}

double TerminalView::measure_paint() {
  constexpr int kRuns = 50;
  CClientDC dc(this);
  CRect client;
  GetClientRect(&client);
  hide_overlay(dc);
  LARGE_INTEGER frequency, start, end;
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&start);
  for (int i = 0; i < kRuns; ++i) {
    paint_all(dc, client);
    GdiFlush();
  }
  QueryPerformanceCounter(&end);
  show_overlay(dc);
  return 1000.0 * static_cast<double>(end.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart) /
         kRuns;
}

}  // namespace openpcomm
