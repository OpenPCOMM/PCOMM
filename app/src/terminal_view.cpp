// SPDX-License-Identifier: AGPL-3.0-only
#include "terminal_view.h"

#include <imm.h>

#include "openpcomm/api_types.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "high_contrast.h"
#include "language.h"
#include "language_font.h"
#include "openpcomm/contrast.h"
#include "openpcomm/oia.h"
#include "openpcomm/utf8.h"
#include "openpcomm/vt_keyboard.h"
#include "symbols.h"
#include "text.h"

namespace openpcomm {

namespace {

constexpr UINT_PTR kBlinkTimer = 1;
constexpr UINT kBlinkTime = 500;  // Milliseconds.
constexpr int kMinFontHeight = 4;
constexpr UINT kExtended = 0x0100;  // A flag of the keys at the right side.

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

/// Change a color from 0xRRGGBB to the order of Windows.
COLORREF to_colorref(std::uint32_t rgb) { return RGB(rgb >> 16 & 0xff, rgb >> 8 & 0xff, rgb & 0xff); }
/// Change a color from the order of Windows to 0xRRGGBB.
std::uint32_t from_colorref(COLORREF c) {
  return std::uint32_t{GetRValue(c)} << 16 | std::uint32_t{GetGValue(c)} << 8 | GetBValue(c);
}

/// Return the number of a key and the state of Shift, Ctrl and Alt.
/// @param key    The code of Windows.
/// @param flags  The flags of the message of Windows.
KeyChord chord_now(UINT key, UINT flags) {
  const auto down = [](int code) { return (GetKeyState(code) & 0x8000) != 0; };
  KeyChord out{0, down(VK_SHIFT), down(VK_CONTROL), down(VK_MENU)};
#ifdef _WIN32
  // A program that makes key messages can forget the scan code.
  const UINT scan = (flags & 0xff) != 0 ? flags & 0xff : MapVirtualKey(key, 0);
#else
  // The messages have the key codes of Linux or the Mac, not those of a PC.
  const UINT scan = MapVirtualKey(key, 0);
#endif
  out.position = key_position(static_cast<std::uint8_t>(scan), (flags & kExtended) != 0);
  if (out.control && key >= 'A' && key <= 'Z') {
    // Ctrl+C is always the key with the letter C. On a French keyboard, for
    // example, some letters are at different places.
    out.position = letter_position(static_cast<char>(key));
  } else if ((key >= VK_NUMPAD0 && key <= VK_NUMPAD9) || key == VK_DECIMAL) {
    out.position |= position::kNumLock;
  }
  return out;
}

#ifndef UNICODE
/// Return the code page of the characters that the keyboard sends. It can be a
/// different one than the code page of Windows.
UINT keyboard_code_page() {
  char number[8] = "";
  const LCID locale = MAKELCID(LOWORD(reinterpret_cast<ULONG_PTR>(::GetKeyboardLayout(0))), SORT_DEFAULT);
  ::GetLocaleInfoA(locale, LOCALE_IDEFAULTANSICODEPAGE, number, sizeof number);
  const int page = std::atoi(number);
  return page == 0 ? CP_ACP : static_cast<UINT>(page);
}
#endif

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
  ON_MESSAGE(WM_IME_STARTCOMPOSITION, &TerminalView::OnStartComposition)
  ON_MESSAGE(WM_IME_COMPOSITION, &TerminalView::OnComposition)
  ON_WM_LBUTTONDOWN()
  ON_WM_LBUTTONUP()
  ON_WM_LBUTTONDBLCLK()
  ON_WM_RBUTTONDOWN()
  ON_WM_RBUTTONUP()
  ON_WM_RBUTTONDBLCLK()
  ON_WM_MBUTTONDOWN()
  ON_WM_MBUTTONUP()
  ON_WM_MBUTTONDBLCLK()
  ON_WM_MOUSEMOVE()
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

void TerminalView::set_session(Session* session, int code_page) {
  session_ = session;
  language_charset_ = language_charset(code_page);
  show_mark(std::nullopt);
  image_.clear();
  // Only a VT session keeps old rows.
  scroll_bar_ = {-1, -1};
  ShowScrollBar(SB_VERT, keyboard() == KeyboardType::KeyboardVt);
  select_font();
  refresh();
}

void TerminalView::set_appearance(const Appearance& appearance) {
  appearance_ = appearance;
  high_contrast_ = high_contrast();
  colors_ = high_contrast_
                ? high_contrast_colors(appearance.colors, system_color(COLOR_WINDOW), system_color(COLOR_WINDOWTEXT))
                : appearance.colors;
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
  oia_font_.DeleteObject();
  other_fonts_.clear();
  const auto create = [height, this](CFont& font, BYTE charset) {
    font.CreateFont(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0, charset, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, to_window(appearance_.font));
  };
  create(font_, DEFAULT_CHARSET);
  create(oia_font_, program_charset());
  CClientDC dc(this);
  CFont* old = dc.SelectObject(&font_);
  TEXTMETRIC metrics;
  dc.GetTextMetrics(&metrics);
  dc.SelectObject(old);
  cell_ = CSize(std::max<int>(metrics.tmAveCharWidth, 1), std::max<int>(metrics.tmHeight, 1));
  ascent_ = metrics.tmAscent;
}

/// Return the font for the look of a cell.
/// @param cell   The cell. Only its style and the size of its line are important.
/// @param special  True for a font with the characters of the language.
CFont& TerminalView::font_for(const DisplayCell& cell, bool special) {
  const bool tall = cell.line == LineSize::DoubleTop || cell.line == LineSize::DoubleBottom;
  const bool wide = cell.line != LineSize::Normal;
  const int style = cell.bold | cell.italic << 1 | wide << 2 | tall << 3 | special << 4;
  if (style == 0) {
    return font_;
  }
  CFont& font = other_fonts_[style];
  if (font.GetSafeHandle() == nullptr) {
    LOGFONT description{};
    font_.GetLogFont(&description);
    if (special) {
      // Windows selects a different font if this one does not have the set.
      description.lfCharSet = language_charset_;
    }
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

COLORREF TerminalView::color(Color value) const { return to_colorref(to_rgb(value, colors_)); }

/// Return the color for a text on a background. In a high contrast, it is
/// always easy to read.
COLORREF TerminalView::text_color(COLORREF text, COLORREF background) const {
  return high_contrast_ ? to_colorref(readable_color(from_colorref(text), from_colorref(background))) : text;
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
    if (appearance_.sound) {
      MessageBeep(MB_OK);
    }
    if (on_alarm_) {
      on_alarm_();
    }
  }
  const OperatorInfo info = session_->info();
  const bool info_changed = info != info_;
  info_ = info;
  show_scroll_bar();
  // The places of the hotspots can change only with the characters.
  std::vector<CellRun> spots = runs.empty() ? hotspots_ : find_hotspots();
  if (resized) {
    hotspots_ = std::move(spots);
    mark_.reset();
    select_font();
    return;
  }
  const CPoint cursor = cursor_cell();
  if (runs.empty() && !info_changed && cursor == overlay_ && screen.cursor_visible() == overlay_has_cursor_) {
    return;
  }
  CClientDC dc(this);
  hide_overlay(dc);
  if (spots != hotspots_) {
    // Remove the old buttons.
    for (const CellRun& spot : std::exchange(hotspots_, std::move(spots))) {
      paint_cells(dc, spot.row, spot.column, spot.length);
    }
  }
  for (const CellRun& run : runs) {
    paint_cells(dc, run.row, run.column, run.length);
  }
  paint_hotspots(dc);
  if (info_changed) {
    paint_oia(dc);
  }
  cursor_hidden_ = false;
  show_overlay(dc);
  tell_screen_reader(runs, info_changed);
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
  paint_hotspots(dc);
  paint_oia(dc);
}

/// Draw the edges of the places that show as buttons.
void TerminalView::paint_hotspots(CDC& dc) {
  for (const CellRun& spot : hotspots_) {
    if (spot.row < image_.rows() && spot.column + spot.length <= image_.columns()) {
      CRect rect = cell_rect(spot.row, spot.column, spot.length);
      dc.Draw3dRect(&rect, high_contrast_ ? color(Color::White) : RGB(255, 255, 255),
                    high_contrast_ ? color(Color::White) : RGB(128, 128, 128));
    }
  }
}

/// Return the cells where the view shows the hotspots.
std::vector<CellRun> TerminalView::find_hotspots() const {
  std::vector<CellRun> out = hotspot_source_ && session_ != nullptr ? hotspot_source_() : std::vector<CellRun>();
  for (CellRun& spot : out) {
    spot = session_->screen().shown(spot);
  }
  return out;
}

void TerminalView::set_hotspots(std::function<std::vector<CellRun>()> source) {
  hotspot_source_ = std::move(source);
  hotspots_ = find_hotspots();
  if (GetSafeHwnd() != nullptr) {
    Invalidate();
  }
}

/// Paint characters with the same look.
/// @param dc    The device context. Its colors are set.
/// @param look  The look of the cells.
/// @param rect  The rectangle of the cells.
/// @param text  The characters in UTF-16, one for each cell.
/// @param special  True if the characters need a font for the language of
///                 the session.
void TerminalView::paint_text(CDC& dc, const DisplayCell& look, const CRect& rect, const std::vector<wchar_t>& text, bool special) {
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
  CRect place = rect;
  dc.SelectObject(&font_for(look, special));
  // A picture is the background of its cells.
  const UINT options = look.picture != 0 ? ETO_CLIPPED : ETO_OPAQUE | ETO_CLIPPED;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = piece_end({text.data(), text.size()}, start);
    place.right = end == text.size() ? rect.right : place.left + width * static_cast<int>(end - start);
    ::ExtTextOutW(dc, place.left, top, options, &place, &text[start], static_cast<UINT>(end - start), &widths[start]);
    place.left = place.right;
    start = end;
  }
}

/// Paint the pictures of cells side by side.
/// @param cells       The rectangle of the cells. The pictures fill it.
/// @param position    The position of the first cell.
/// @param count       The number of cells.
/// @param foreground  The color of the characters.
/// @param background  The color of the background.
void TerminalView::paint_pictures(CDC& dc, const CRect& cells, int position, int count, COLORREF foreground,
                                  COLORREF background) {
  const CellPicture picture = session_->screen().pictures(position, count);
  const std::vector<std::uint32_t> pixels =
      picture.to_rgb(from_colorref(foreground), from_colorref(background), colors_);
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof info.bmiHeader;
  info.bmiHeader.biWidth = picture.columns;
  info.bmiHeader.biHeight = -picture.rows;  // The first row is at the top.
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  dc.SetStretchBltMode(COLORONCOLOR);
  ::StretchDIBits(dc, cells.left, cells.top, cells.Width(), cells.Height(), 0, 0, picture.columns, picture.rows,
                  pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
}

/// Paint a character that has a bitmap from the screen.
/// @param cell  The rectangle of the character. The bitmap fills it.
/// @param bold  True to make each line one pixel thicker.
void TerminalView::paint_bitmap(CDC& dc, const CRect& cell, char32_t character, bool bold, COLORREF foreground,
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
    std::uint32_t pixels = screen.bitmap_row(character, size.rows - 1 - row) << (32 - size.columns);
    if (bold) {
      pixels |= pixels >> 1;
    }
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
    // Cells with different pictures can go together.
    a.picture = a.picture != 0 && b.picture != 0 ? b.picture : a.picture;
    return a == b;
  };
  while (column < end) {
    const DisplayCell& look = image_.at(row, column);
    const int start = column;
    text.clear();
    bool has_symbols = look.bitmap;
    // A wide character uses two cells. The second one is empty.
    const int step = look.wide ? 2 : 1;
    const auto is_special = [](const DisplayCell& cell) { return cell.wide || needs_language_font(cell.character); };
    const bool special = is_special(look);
    for (; column < end && same_look(look, image_.at(row, column)) && is_special(image_.at(row, column)) == special;
         column += step) {
      const char32_t character = image_.at(row, column).character;
      if (look.bitmap || is_symbol(character)) {
        has_symbols = true;
        text.push_back(L' ');
      } else {
        append_utf16(text, character);
      }
    }
    has_blink_ = has_blink_ || look.blink;
    COLORREF foreground = color(look.foreground);
    COLORREF background = color(look.background);
    if (look.reverse) {
      std::swap(foreground, background);
    }
    // A text with the color of its background is hidden, and stays hidden.
    if (look.foreground != look.background) {
      foreground = text_color(foreground, background);
    }
    if (look.blink && blink_hidden_) {
      foreground = background;
    }
    dc.SetTextColor(foreground);
    dc.SetBkColor(background);
    const CRect rect = cell_rect(row, start, column - start);
    const int old_mode = dc.SetBkMode(look.picture != 0 ? TRANSPARENT : OPAQUE);
    if (look.picture != 0) {
      paint_picture(dc, line, rect, [&](const CRect& whole) {
        paint_pictures(dc, whole, row * image_.columns() + start, column - start, foreground, background);
      });
    }
    paint_text(dc, look, rect, text, special);
    dc.SetBkMode(old_mode);
    if (look.underline && line != LineSize::DoubleTop) {
      dc.FillSolidRect(rect.left, rect.top + std::min<int>(ascent_ + 1, cell_.cy - 1), rect.Width(), 1, foreground);
    }
    if (look.strike) {
      dc.FillSolidRect(rect.left, rect.top + cell_.cy / 2, rect.Width(), 1, foreground);
    }
    for (int at = start; (has_symbols || look.separator) && at < column; at += step) {
      const CRect cell = cell_rect(row, at, step);
      const char32_t character = image_.at(row, at).character;
      if (look.bitmap) {
        paint_picture(dc, line, cell, [&](const CRect& whole) {
          paint_bitmap(dc, whole, character, look.bold, foreground, background);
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

/// Paint the operator information area.
void TerminalView::paint_oia(CDC& dc) {
  CRect client;
  GetClientRect(&client);
  const CRect row(origin_.x, oia_top() + 1, origin_.x + image_.columns() * cell_.cx, oia_top() + 1 + cell_.cy);
  CFont* old_font = dc.SelectObject(&oia_font_);
  dc.FillSolidRect(origin_.x, oia_top(), row.Width(), 1, color(Color::Blue));
  dc.SetTextColor(text_color(color(Color::Turquoise), color(Color::Neutral)));
  dc.SetBkColor(color(Color::Neutral));
  CString text = utf8_to_window(oia_line());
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
  const CRect cell = cell_rect(overlay_.y, overlay_.x, overlay_is_wide_ ? 2 : 1);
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
  if (mark_) {
    constexpr int kFrame = 2;
    const int left = origin_.x + mark_->column * cell_.cx, top = origin_.y + mark_->row * cell_.cy;
    const int across = mark_->columns * cell_.cx, down = mark_->rows * cell_.cy;
    invert(left, top, across, kFrame);
    invert(left, top + down - kFrame, across, kFrame);
    invert(left, top + kFrame, kFrame, down - 2 * kFrame);
    invert(left + across - kFrame, top + kFrame, kFrame, down - 2 * kFrame);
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

/// Return the column and the row where the view shows the cursor.
CPoint TerminalView::cursor_cell() const {
  const Screen& screen = session_->screen();
  const int place = screen.shown(screen.cursor());
  return {place % screen.columns(), place / screen.columns()};
}

void TerminalView::show_overlay(CDC& dc) {
  if (!overlay_shown_ && session_ != nullptr && image_.columns() > 0) {
    const Screen& screen = session_->screen();
    overlay_ = cursor_cell();
    overlay_has_cursor_ = screen.cursor_visible();
    overlay_is_wide_ = overlay_.y < image_.rows() && overlay_.x < image_.columns() && image_.at(overlay_.y, overlay_.x).wide;
    invert_overlay(dc);
    overlay_shown_ = true;
    place_caret();
  }
}

void TerminalView::hide_overlay(CDC& dc) {
  if (overlay_shown_) {
    invert_overlay(dc);
    overlay_shown_ = false;
  }
}

// ---------------------------------------------------------------------------
// The screen reader

/// Put the hidden cursor of Windows at the cursor of the session.
void TerminalView::place_caret() {
#ifdef _WIN32
  if (GetFocus() == this) {
    const CRect cell = cell_rect(overlay_.y, overlay_.x);
    ::SetCaretPos(cell.left, cell.top);
  }
#endif
}

/// Return the text of the information area, without the place of the cursor.
std::string TerminalView::oia_line() const { return oia_text(info_, keyboard(), translation()); }

/// Return the characters of a row in UTF-8, without the spaces at the end.
std::string TerminalView::row_text(int row) const {
  std::wstring out;
  std::size_t end = 0;
  for (int column = 0; column < image_.columns(); ++column) {
    const DisplayCell& cell = image_.at(row, column);
    append_utf16(out, cell.character);
    if (cell.character != U' ') {
      end = out.size();
    }
    column += cell.wide ? 1 : 0;
  }
  out.resize(end);
  return to_utf8(out);
}

std::string TerminalView::accessible_name() const {
  CString title;
  GetParentFrame()->GetWindowText(title);
  return window_to_utf8(title);
}

std::string TerminalView::accessible_value() const {
  std::string out;
  for (int row = 0; row < image_.rows(); ++row) {
    out += row_text(row) + "\n";
  }
  return out;
}

AccessibleItem TerminalView::accessible_item(int index) const {
  AccessibleItem out;
  if (index < image_.rows()) {
    out.name = row_text(index);
    if (out.name.empty()) {
      out.name = window_to_utf8(tr("Empty row"));
    }
    out.place = cell_rect(index, 0, image_.columns());
  } else {
    out.name = oia_line();
    out.place = CRect(CPoint(origin_.x, oia_top() + 1), CSize(image_.columns() * cell_.cx, cell_.cy));
  }
  return out;
}

/// Tell a screen reader about changes.
/// @param runs          The cells that changed.
/// @param info_changed  True if the information area changed.
void TerminalView::tell_screen_reader(const std::vector<CellRun>& runs, bool info_changed) {
  if (GetFocus() != this || image_.rows() == 0) {
    return;
  }
  int last = -1;
  for (const CellRun& run : runs) {
    // The runs of one row follow each other.
    if (std::exchange(last, run.row) != run.row) {
      tell_changed(*this, run.row);
    }
  }
  if (info_changed) {
    tell_changed(*this, image_.rows());
  }
  if (std::exchange(told_row_, accessible_focus()) != accessible_focus()) {
    tell_focus(*this, accessible_focus());
  }
}

// ---------------------------------------------------------------------------
// The marked block

std::optional<Block> TerminalView::mark() const {
  return mark_ ? std::optional(session_->screen().shown(*mark_)) : std::nullopt;
}

void TerminalView::set_mark(std::optional<Block> block) {
  show_mark(block ? std::optional(session_->screen().shown(*block)) : std::nullopt);
}

/// Mark a block, or remove the mark.
/// @param block  The block where the view shows it.
void TerminalView::show_mark(std::optional<Block> block) {
  if (GetSafeHwnd() == nullptr) {
    mark_ = block;
    return;
  }
  CClientDC dc(this);
  hide_overlay(dc);
  mark_ = block;
  if (mark_) {
    mark_from_ = CPoint(mark_->column, mark_->row);
    mark_to_ = CPoint(mark_->column + mark_->columns - 1, mark_->row + mark_->rows - 1);
  }
  show_overlay(dc);
}

/// Do a command that only changes the mark.
/// @return False for a different command.
bool TerminalView::mark_command(Command command) {
  const Screen& screen = session_->screen();
  const auto is_one_of = [command](Command first, Command last) { return command >= first && command <= last; };
  if (command == Command::Unmark) {
    show_mark(std::nullopt);
    return true;
  }
  if (command == Command::SelectAll) {
    show_mark(Block{0, 0, screen.rows(), screen.columns()});
    return true;
  }
  const bool moves = is_one_of(Command::MoveMarkUp, Command::MoveMarkRight);
  if (!moves && !is_one_of(Command::MarkUp, Command::MarkRight)) {
    return false;
  }
  if (!mark_) {
    // The first key marks the position of the cursor.
    const CPoint cursor = cursor_cell();
    show_mark(Block{cursor.y, cursor.x, 1, 1});
    return true;
  }
  const CSize kSteps[] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};  // Up, down, left and right.
  const CSize step = kSteps[static_cast<int>(command) - static_cast<int>(moves ? Command::MoveMarkUp : Command::MarkUp)];
  const CPoint from = moves ? mark_from_ + step : mark_from_, to = mark_to_ + step;
  const CRect all(0, 0, screen.columns(), screen.rows());
  if (all.PtInRect(from) && all.PtInRect(to)) {
    show_mark(Block::between(from.y, from.x, to.y, to.x));
    mark_from_ = from;
    mark_to_ = to;
  }
  return true;
}

/// Return the cell of a point: its column and its row.
CPoint TerminalView::cell_at(CPoint point) const {
  return {std::clamp<int>((point.x - origin_.x) / cell_.cx, 0, image_.columns() - 1),
          std::clamp<int>((point.y - origin_.y) / cell_.cy, 0, image_.rows() - 1)};
}

void TerminalView::OnMouseMove(UINT flags, CPoint point) {
  const CPoint cell = drag_ == Drag::None ? CPoint() : cell_at(point);
  if (drag_ == Drag::None || cell == drag_from_) {
    CWnd::OnMouseMove(flags, point);
    return;
  }
  if (drag_ == Drag::Press) {
    drag_ = mark_ && mark_->contains(drag_from_.y, drag_from_.x) ? Drag::Move : Drag::Mark;
  }
  if (drag_ == Drag::Mark) {
    show_mark(Block::between(drag_from_.y, drag_from_.x, cell.y, cell.x));
    return;
  }
  Block block = *mark_;
  block.row = std::clamp<int>(block.row + cell.y - drag_from_.y, 0, image_.rows() - block.rows);
  block.column = std::clamp<int>(block.column + cell.x - drag_from_.x, 0, image_.columns() - block.columns);
  drag_from_ = cell;
  show_mark(block);
}

/// Learn that the left button went up after it started a mark.
void TerminalView::release_mark_button(CPoint point) {
  const Drag drag = std::exchange(drag_, Drag::None);
  if (drag == Drag::Press) {
    // The mouse did not move, thus this is a click.
    show_mark(std::nullopt);
    const int position = position_at(point);
    if (!on_click_ || !on_click_({MouseEvent::Button::Left, false, drag_shift_, drag_control_}, position)) {
      for (const auto action : {MouseEvent::Action::Press, MouseEvent::Action::Release}) {
        tell_mouse(MouseEvent::Button::Left, action, drag_shift_, position);
      }
    }
  } else if (on_mark_) {
    on_mark_();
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
    paint_hotspots(dc);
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
#ifdef _WIN32
  // This cursor of Windows stays hidden. It shows the place to a screen
  // reader and to a magnifier.
  ::CreateCaret(m_hWnd, nullptr, cell_.cx, cell_.cy);
  place_caret();
#endif
  told_row_ = -1;
  tell_screen_reader({}, false);
}

void TerminalView::OnKillFocus(CWnd* next) {
  CWnd::OnKillFocus(next);
  control_key_.reset();
#ifdef _WIN32
  ::DestroyCaret();
#endif
}

void TerminalView::press(Key key) {
  if (session_ != nullptr && !(key_filter_ && key_filter_(api_key(key)))) {
    session_->key(key);
    if (on_input_) {
      on_input_();
    }
    refresh();
  }
}

/// Type a character in the session.
void TerminalView::type(char32_t character) {
  if (key_filter_ && key_filter_(character)) {
    return;
  }
  session_->type(character);
  if (on_input_) {
    on_input_();
  }
  refresh();
}

void TerminalView::perform(const Action& action) {
  if (session_ == nullptr) {
    return;
  }
  if (on_command_ && (std::holds_alternative<Command>(action) || std::holds_alternative<RunMacro>(action))) {
    on_command_(action);
  }
  // One row of the last page stays on the screen.
  const int page = session_->screen().rows() - 1;
  if (const auto* key = std::get_if<Key>(&action)) {
    press(*key);
  } else if (const auto* typed = std::get_if<TypeText>(&action)) {
    for (std::string_view text = typed->text; !text.empty();) {
      type(take_utf8(text));
    }
  } else if (action == Action(Command::ScrollUp) || action == Action(Command::ScrollDown)) {
    scroll(action == Action(Command::ScrollUp) ? page : -page);
  } else if (const auto* command = std::get_if<Command>(&action); command != nullptr && mark_command(*command)) {
    return;
  } else if (on_action_) {
    on_action_(action);
  }
}

/// Do the action of a PC key.
/// @param key    The code of Windows.
/// @param flags  The flags of the message of Windows.
/// @return False if the key has no action.
bool TerminalView::handle_key(UINT key, UINT flags) {
  KeyChord chord = chord_now(key, flags);
  if (keyboard() == KeyboardType::KeyboardVt && chord.control && !chord.shift && !chord.alt &&
      (key == VK_SPACE || (key >= '2' && key <= '8')) && keyboard_map_.find(chord) == nullptr) {
    // Windows makes no control characters for these keys.
    type(*vt_control(key));
    return true;
  }
  const Action* action = keyboard_map_.find(chord);
  if (action == nullptr && (chord.control || chord.alt)) {
    // These keys have no digit together with Ctrl or Alt.
    chord.position &= static_cast<std::uint8_t>(~position::kNumLock);
    action = keyboard_map_.find(chord);
  }
  if (action == nullptr) {
    return false;
  }
  // The action can change the map.
  perform(Action(*action));
  return true;
}

/// Learn that a key went down.
void TerminalView::key_down(UINT key, UINT flags) {
  constexpr UINT kWasDown = 0x4000;
  if (key == VK_CONTROL) {
    // A Ctrl key has its own action if the user presses no other key at the
    // same time.
    if ((flags & kWasDown) == 0) {
      control_key_ = chord_now(key, flags);
      control_key_->control = false;
    }
    skip_character_ = true;
    return;
  }
  control_key_.reset();
  skip_character_ = handle_key(key, flags);
}

void TerminalView::OnKeyDown(UINT key, UINT repeat, UINT flags) {
  key_down(key, flags);
  if (!skip_character_) {
    CWnd::OnKeyDown(key, repeat, flags);
  }
}

void TerminalView::OnKeyUp(UINT key, UINT repeat, UINT flags) {
  if (key == VK_CONTROL && control_key_) {
    if (const Action* action = keyboard_map_.find(*std::exchange(control_key_, std::nullopt))) {
      perform(Action(*action));
    }
    return;
  }
  CWnd::OnKeyUp(key, repeat, flags);
}

void TerminalView::OnSysKeyDown(UINT key, UINT repeat, UINT flags) {
  // Windows sends F10 and the Alt keys here.
  key_down(key, flags);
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
  MultiByteToWideChar(keyboard_code_page(), 0, &narrow, 1, &wide, 1);
#endif
  type_unit(wide);
}

/// Type one UTF-16 unit. Some characters have two of them.
void TerminalView::type_unit(wchar_t unit) {
  const char32_t value = static_cast<char16_t>(unit);
  if (value >= 0xd800 && value < 0xdc00) {
    first_unit_ = unit;
    return;
  }
  const char32_t first = static_cast<char16_t>(std::exchange(first_unit_, wchar_t{}));
  const bool second = value >= 0xdc00 && value < 0xe000;
  if (second && first == 0) {
    return;
  }
  type(second ? 0x10000 + ((first & 0x3ff) << 10) + (value & 0x3ff) : value);
}

/// Put the input method at the cursor.
void TerminalView::place_input_method() {
  const CPoint cursor = cursor_cell();
  input_method_.place(cell_rect(cursor.y, cursor.x).TopLeft(), font_);
}

LRESULT TerminalView::OnStartComposition(WPARAM, LPARAM) {
  if (session_ != nullptr) {
    place_input_method();
  }
  return Default();
}

/// Type the text that the user completed. The input method shows the other
/// text.
/// @param changes  The parts that changed.
LRESULT TerminalView::OnComposition(WPARAM first, LPARAM changes) {
  if ((changes & GCS_RESULTSTR) == 0 || session_ == nullptr) {
    return Default();
  }
  skip_character_ = false;
  for (const wchar_t unit : input_method_.result()) {
    type_unit(unit);
  }
  place_input_method();
  // The remainder can start the next text. Without the result, Windows does
  // not make characters of it.
  changes &= ~static_cast<LPARAM>(GCS_RESULTSTR);
  return changes == 0 ? 0 : DefWindowProc(WM_IME_COMPOSITION, first, changes);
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
  return session_->screen().shown(row * image_.columns() + column);
}

void TerminalView::click(int position) {
  tell_mouse(MouseEvent::Button::Left, MouseEvent::Action::Press, false, position);
  tell_mouse(MouseEvent::Button::Left, MouseEvent::Action::Release, false, position);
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
  // Shift marks a block also if the host gets the mouse events.
  const bool shift = (flags & MK_SHIFT) != 0;
  const MouseClick click{button, action == MouseEvent::Action::DoubleClick, shift, (flags & MK_CONTROL) != 0};
  if (release ? std::exchange(filtered_, false) : filtered_ = filter_click_ && filter_click_(click, position_at(point))) {
    return;
  }
  if (button == MouseEvent::Button::Left) {
    if (action == MouseEvent::Action::Press && (shift || !session_->wants_mouse())) {
      drag_ = Drag::Press;
      drag_shift_ = shift;
      drag_control_ = (flags & MK_CONTROL) != 0;
      drag_from_ = cell_at(point);
      return;
    }
    if (release && drag_ != Drag::None) {
      release_mark_button(point);
      return;
    }
  }
  // The host gets the clicks if it asked for them.
  if (!release && !session_->wants_mouse() && on_click_ && on_click_(click, position_at(point))) {
    return;
  }
  tell_mouse(button, action, shift, position_at(point));
}

/// Give an event of the mouse to the session.
void TerminalView::tell_mouse(MouseEvent::Button button, MouseEvent::Action action, bool shift, int position) {
  session_->mouse({button, action, shift, position});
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

PrintPicture TerminalView::picture() {
  PrintPicture out;
  out.columns = image_.columns() * cell_.cx;
  out.rows = image_.rows() * cell_.cy;
  out.pixels.resize(static_cast<std::size_t>(out.columns) * static_cast<std::size_t>(out.rows));
  CRect client;
  GetClientRect(&client);
  CClientDC dc(this);
  CDC memory;
  CBitmap bitmap;
  memory.CreateCompatibleDC(&dc);
  bitmap.CreateCompatibleBitmap(&dc, std::max<int>(client.right, origin_.x + out.columns),
                                std::max<int>(client.bottom, origin_.y + out.rows));
  CBitmap* const old = memory.SelectObject(&bitmap);
  paint_all(memory, client);

  // Copy only the cells, in 32 bits for each pixel.
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof info.bmiHeader;
  info.bmiHeader.biWidth = out.columns;
  info.bmiHeader.biHeight = -out.rows;  // The first row is at the top.
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  CBitmap cells;
  if (cells.Attach(::CreateDIBSection(dc.m_hDC, &info, DIB_RGB_COLORS, &bits, nullptr, 0))) {
    CDC target;
    target.CreateCompatibleDC(&dc);
    CBitmap* const last = target.SelectObject(&cells);
    target.BitBlt(0, 0, out.columns, out.rows, &memory, origin_.x, origin_.y, SRCCOPY);
    GdiFlush();
    std::ranges::transform(std::span(static_cast<const std::uint32_t*>(bits), out.pixels.size()), out.pixels.begin(),
                           [](std::uint32_t pixel) { return pixel & 0xffffff; });
    target.SelectObject(last);
  }
  memory.SelectObject(old);
  return out;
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
