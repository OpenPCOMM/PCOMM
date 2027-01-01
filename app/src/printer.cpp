// SPDX-License-Identifier: AGPL-3.0-only
#include "printer.h"

#include <afxdlgs.h>

#include <algorithm>
#include <vector>

#include "openpcomm/print_text.h"

namespace openpcomm {

namespace {

// The characters in one line of paper. The font fits a usual page of 80
// characters, or a longer line of a wide screen.
constexpr int kColumns = 80, kMaxColumns = 132;

/// The paper of a printer and a font that fits the text.
class Paper {
 public:
  /// @param dc       The printer.
  /// @param columns  The number of characters in one line.
  Paper(CDC& dc, int columns) : dc_(dc) {
    // The margins are half an inch from the edge of the paper.
    const CPoint margin(dc.GetDeviceCaps(LOGPIXELSX) / 2, dc.GetDeviceCaps(LOGPIXELSY) / 2);
    const CPoint offset(dc.GetDeviceCaps(PHYSICALOFFSETX), dc.GetDeviceCaps(PHYSICALOFFSETY));
    const CSize paper(dc.GetDeviceCaps(PHYSICALWIDTH), dc.GetDeviceCaps(PHYSICALHEIGHT));
    area_ = CRect(margin - CSize(offset), paper - CSize(2 * margin.x, 2 * margin.y));
    cell_.cx = std::max<int>(area_.Width() / columns, 1);
    // The largest font is 12 points.
    cell_.cx = std::min<int>(cell_.cx, dc.GetDeviceCaps(LOGPIXELSX) / 10);
    font_.CreateFont(-MulDiv(cell_.cx, 5, 3), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                     OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, _T("Courier New"));
    CFont* const old = dc.SelectObject(&font_);
    TEXTMETRIC metrics{};
    dc.GetTextMetrics(&metrics);
    dc.SelectObject(old);
    cell_.cy = std::max<int>(metrics.tmHeight, 1);
    rows_ = std::max<int>(area_.Height() / cell_.cy, 1);
  }

  /// Return the number of lines on one page.
  int rows() const { return rows_; }

  /// Print one page.
  /// @return False if there is an error.
  bool print(const PrintText::Page& page) {
    if (dc_.StartPage() <= 0) {
      return false;
    }
    // StartPage can change the font, thus each page selects it.
    CFont* const old = dc_.SelectObject(&font_);
    int y = area_.top;
    for (const std::u32string& line : page) {
      draw(line, y);
      y += cell_.cy;
    }
    dc_.SelectObject(old);
    return dc_.EndPage() > 0;
  }

 private:
  /// Draw one line. Each character has the same width.
  void draw(const std::u32string& line, int y) {
    std::wstring text;
    std::vector<int> widths;
    for (const char32_t c : line) {
      if (c < 0x10000) {
        text.push_back(static_cast<wchar_t>(c));
      } else {
        // These characters are two units of UTF-16.
        text.push_back(static_cast<wchar_t>(0xd7c0 + (c >> 10)));
        widths.push_back(0);
        text.push_back(static_cast<wchar_t>(0xdc00 | (c & 0x3ff)));
      }
      widths.push_back(cell_.cx);
    }
    ::ExtTextOutW(dc_.m_hDC, area_.left, y, 0, nullptr, text.c_str(), static_cast<UINT>(text.size()), widths.data());
  }

  CDC& dc_;
  CRect area_;
  CSize cell_;
  int rows_ = 1;
  CFont font_;
};

}  // namespace

CString print_text(const CString& title, const std::string& text) {
  CPrintDialog dialog(FALSE);
  CDC dc;
  if (!dialog.GetDefaults() || !dc.Attach(dialog.CreatePrinterDC())) {
    return _T("The host sent text for a printer, but there is no default printer.");
  }
  const PrintText content(text);
  const int columns = std::clamp(content.width(), kColumns, kMaxColumns);
  Paper paper(dc, columns);
  bool good = dc.StartDoc(title) > 0;
  if (good) {
    for (const PrintText::Page& page : content.pages(columns, paper.rows())) {
      good = good && paper.print(page);
    }
    good ? dc.EndDoc() : dc.AbortDoc();
  }
  return good ? CString() : CString(_T("The printer cannot print the text of the host."));
}

}  // namespace openpcomm
