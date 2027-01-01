// SPDX-License-Identifier: AGPL-3.0-only
#include "printer.h"

#include <afxdlgs.h>
#ifdef _WIN32
#include <winspool.h>
#endif

#include <algorithm>
#include <map>
#include <numeric>
#include <tuple>

#include "language_font.h"
#include "symbols.h"
#include "text.h"

namespace openpcomm {

namespace {

/// Return a color of the library for Windows.
COLORREF to_windows(std::uint32_t color) { return RGB(color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff); }

/// Return the settings of a printer driver with the direction of the paper.
/// @param name       The name of the printer.
/// @param landscape  True if the long side is at the top.
/// @return The bytes of a DEVMODE, or no bytes if there is an error.
std::vector<BYTE> driver_settings(const CString& name, bool landscape) {
#ifdef _WIN32
  HANDLE printer = nullptr;
  CString copy = name;
  if (!::OpenPrinter(copy.GetBuffer(0), &printer, nullptr)) {
    return {};
  }
  std::vector<BYTE> out;
  const auto properties = [&](DEVMODE* to, DEVMODE* from, DWORD mode) {
    return ::DocumentProperties(nullptr, printer, copy.GetBuffer(0), to, from, mode);
  };
  if (const LONG size = properties(nullptr, nullptr, 0); size > 0) {
    out.resize(static_cast<std::size_t>(size));
    auto* const mode = reinterpret_cast<DEVMODE*>(out.data());
    bool good = properties(mode, nullptr, DM_OUT_BUFFER) == IDOK;
    if (good && landscape) {
      mode->dmFields |= DM_ORIENTATION;
      mode->dmOrientation = DMORIENT_LANDSCAPE;
      good = properties(mode, mode, DM_IN_BUFFER | DM_OUT_BUFFER) == IDOK;
    }
    if (!good) {
      out.clear();
    }
  }
  ::ClosePrinter(printer);
  return out;
#else
  static_cast<void>(name);
  static_cast<void>(landscape);
  return {};
#endif
}

/// Put data in memory of Windows for a dialog.
HGLOBAL global_copy(const void* data, std::size_t size) {
  const HGLOBAL out = ::GlobalAlloc(GMEM_MOVEABLE, size);
  if (void* const to = out == nullptr ? nullptr : ::GlobalLock(out)) {
    std::copy_n(static_cast<const BYTE*>(data), size, static_cast<BYTE*>(to));
    ::GlobalUnlock(out);
  }
  return out;
}

/// Return the name of the default printer, or an empty text.
CString default_printer() {
  CPrintDialog dialog(FALSE);
  const bool found = dialog.GetDefaults() != FALSE;
  const CString out = found ? dialog.GetDeviceName() : CString();
  for (const HGLOBAL memory : {dialog.m_pd.hDevMode, dialog.m_pd.hDevNames}) {
    if (memory != nullptr) {
      ::GlobalFree(memory);
    }
  }
  return out;
}

/// Draws printed pages on the device context of a printer.
class PagePainter {
 public:
  /// @param dc    The printer.
  /// @param font  The name of the font.
  /// @param code_page  The host code page, for the font of wide characters.
  PagePainter(CDC& dc, const CString& font, int code_page)
      : dc_(dc), font_(font), language_charset_(language_charset(code_page)), dots_(dc.GetDeviceCaps(LOGPIXELSX), dc.GetDeviceCaps(LOGPIXELSY)),
        offset_(dc.GetDeviceCaps(PHYSICALOFFSETX), dc.GetDeviceCaps(PHYSICALOFFSETY)) {}

  /// Draw one page.
  void draw(const PrintPage& page) {
    dc_.SetBkMode(TRANSPARENT);
    for (const PrintPicture& picture : page.pictures) {
      draw(picture);
    }
    for (const PrintRun& run : page.runs) {
      if (!run.text.empty()) {
        draw(run);
      }
    }
  }

 private:
  /// Change a place on the paper to dots of the printer.
  int to_x(int x) const { return MulDiv(x, dots_.cx, kInch) - offset_.x; }
  int to_y(int y) const { return MulDiv(y, dots_.cy, kInch) - offset_.y; }

  void draw(const PrintPicture& picture) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = picture.columns;
    info.bmiHeader.biHeight = -picture.rows;  // The first row is at the top.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    dc_.SetStretchBltMode(COLORONCOLOR);
    const int left = to_x(picture.x), top = to_y(picture.y);
    ::StretchDIBits(dc_.m_hDC, left, top, to_x(picture.x + picture.width) - left, to_y(picture.y + picture.height) - top,
                    0, 0, picture.columns, picture.rows, picture.pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
  }

  /// Draw the characters side by side.
  void draw(const PrintRun& run) {
    const int top = to_y(run.y), bottom = to_y(run.y + run.height);
    const int end = run.x + run.pitch * static_cast<int>(run.text.size());
    const COLORREF color = to_windows(run.style.color), white = RGB(255, 255, 255);
    const COLORREF foreground = run.style.reverse ? white : color, background = run.style.reverse ? color : white;
    if (run.style.reverse) {
      dc_.FillSolidRect(to_x(run.x), top, to_x(end) - to_x(run.x), bottom - top, color);
      dc_.SetBkMode(TRANSPARENT);
    }
    if (run.style.underline) {
      const int height = std::max((bottom - top) / 24, 1);
      dc_.FillSolidRect(to_x(run.x), bottom - 2 * height, to_x(end) - to_x(run.x), height, foreground);
      dc_.SetBkMode(TRANSPARENT);
    }
    // Each character has its exact place. The first unit of a large
    // character has no width.
    std::wstring text;
    std::vector<int> widths;
    for (std::size_t i = 0; i < run.text.size(); ++i) {
      const int left = to_x(run.x + run.pitch * static_cast<int>(i));
      const int right = to_x(run.x + run.pitch * static_cast<int>(i + 1));
      const bool symbol = is_symbol(run.text[i]);
      if (symbol) {
        paint_symbol(dc_, CRect(left, top, right, bottom), run.text[i], foreground, background);
      }
      append_utf16(text, symbol ? U' ' : run.text[i]);
      widths.resize(text.size() - 1);
      widths.push_back(right - left);
    }
    CFont* const old = dc_.SelectObject(&font(run));
    TEXTMETRIC metrics{};
    dc_.GetTextMetrics(&metrics);
    dc_.SetTextColor(foreground);
    const int y = top + (bottom - top - metrics.tmHeight) / 2;
    int x = to_x(run.x);
    for (std::size_t start = 0, end = 0; start < text.size(); start = end) {
      end = piece_end(text, start);
      ::ExtTextOutW(dc_.m_hDC, x, y, 0, nullptr, &text[start], static_cast<UINT>(end - start), &widths[start]);
      x = std::accumulate(widths.begin() + static_cast<std::ptrdiff_t>(start),
                          widths.begin() + static_cast<std::ptrdiff_t>(end), x);
    }
    dc_.SelectObject(old);
  }

  /// Return the font for a run.
  CFont& font(const PrintRun& run) {
    const int height = MulDiv(font_size(run), dots_.cy, kInch);
    const int width = run.style.stretched ? MulDiv(run.pitch, dots_.cx, kInch) : 0;
    const BYTE charset = run.wide || std::ranges::any_of(run.text, needs_language_font) ? language_charset_ : DEFAULT_CHARSET;
    std::unique_ptr<CFont>& out = fonts_[{height, width, run.style.bold, charset}];
    if (!out) {
      out = std::make_unique<CFont>();
      out->CreateFont(-std::max(height, 1), width, 0, 0, run.style.bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                      charset, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, font_);
    }
    return *out;
  }

  CDC& dc_;
  CString font_;
  BYTE language_charset_;  ///< The character set of the language.
  CSize dots_;     ///< The dots of the printer in one inch.
  CPoint offset_;  ///< The part of the paper that the printer cannot use.
  std::map<std::tuple<int, int, bool, BYTE>, std::unique_ptr<CFont>> fonts_;
};

}  // namespace

std::vector<CString> WindowsPrinter::names() {
  std::vector<CString> out;
  // Windows keeps the names in this section for all its versions.
  std::vector<TCHAR> text(32768);
  ::GetProfileString(_T("devices"), nullptr, _T(""), text.data(), static_cast<DWORD>(text.size()));
  for (const TCHAR* name = text.data(); *name != 0; name += lstrlen(name) + 1) {
    out.emplace_back(name);
  }
  return out;
}

std::unique_ptr<WindowsPrinter> WindowsPrinter::open(const PrintSettings& settings) {
  const CString name = settings.printer.empty() ? default_printer() : to_window(settings.printer);
  if (name.IsEmpty()) {
    return nullptr;
  }
  std::unique_ptr<WindowsPrinter> out(new WindowsPrinter);
  const std::vector<BYTE> mode = driver_settings(name, settings.page.landscape);
  const auto* const data = mode.empty() ? nullptr : reinterpret_cast<const DEVMODE*>(mode.data());
  return out->dc_.CreateDC(_T("WINSPOOL"), name, nullptr, data) ? std::move(out) : nullptr;
}

std::unique_ptr<WindowsPrinter> WindowsPrinter::ask(const PrintSettings& settings, CWnd* parent) {
  const CString name = settings.printer.empty() ? default_printer() : to_window(settings.printer);
  CPrintDialog dialog(FALSE, PD_ALLPAGES | PD_USEDEVMODECOPIES | PD_NOPAGENUMS | PD_HIDEPRINTTOFILE | PD_NOSELECTION, parent);
  if (const auto mode = driver_settings(name, settings.page.landscape); !mode.empty()) {
    dialog.m_pd.hDevMode = global_copy(mode.data(), mode.size());
  }
  std::unique_ptr<WindowsPrinter> out(new WindowsPrinter);
  const bool good = dialog.DoModal() == IDOK && out->dc_.Attach(dialog.CreatePrinterDC());
  for (const HGLOBAL memory : {dialog.m_pd.hDevMode, dialog.m_pd.hDevNames}) {
    if (memory != nullptr) {
      ::GlobalFree(memory);
    }
  }
  return good ? std::move(out) : nullptr;
}

PaperSize WindowsPrinter::paper() const {
  return {MulDiv(dc_.GetDeviceCaps(PHYSICALWIDTH), kInch, dc_.GetDeviceCaps(LOGPIXELSX)),
          MulDiv(dc_.GetDeviceCaps(PHYSICALHEIGHT), kInch, dc_.GetDeviceCaps(LOGPIXELSY))};
}

bool WindowsPrinter::print(const PrintDocument& document, const CString& font, int code_page) {
  PagePainter painter(dc_, font, code_page);
  bool good = dc_.StartDoc(utf8_to_window(document.title)) > 0;
  if (!good) {
    return false;
  }
  for (const PrintPage& page : document.pages) {
    good = good && dc_.StartPage() > 0;
    if (good) {
      painter.draw(page);
      good = dc_.EndPage() > 0;
    }
  }
  good ? dc_.EndDoc() : dc_.AbortDoc();
  return good;
}

bool send_to_printer(const PrintSettings& settings, const CString& title, const Bytes& data) {
#ifdef _WIN32
  CString name = settings.printer.empty() ? default_printer() : to_window(settings.printer);
  HANDLE printer = nullptr;
  if (!::OpenPrinter(name.GetBuffer(0), &printer, nullptr)) {
    return false;
  }
  CString job = title;
  TCHAR type[] = _T("RAW");
  DOC_INFO_1 info{job.GetBuffer(0), nullptr, type};
  bool good = ::StartDocPrinter(printer, 1, reinterpret_cast<BYTE*>(&info)) != 0;
  if (good) {
    DWORD written = 0;
    good = ::StartPagePrinter(printer) &&
           ::WritePrinter(printer, const_cast<std::uint8_t*>(data.data()), static_cast<DWORD>(data.size()), &written) &&
           written == data.size() && ::EndPagePrinter(printer);
    good = ::EndDocPrinter(printer) && good;
  }
  ::ClosePrinter(printer);
  return good;
#else
  // Only the spooler of Windows takes data without a driver.
  static_cast<void>(settings), static_cast<void>(title), static_cast<void>(data);
  return false;
#endif
}

Bytes font_file(const CString& name) {
  CFont font;
  font.CreateFont(-32, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
                  DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, name);
  CClientDC dc(nullptr);
  CFont* const old = dc.SelectObject(&font);
  Bytes out;
  // Many fonts for Chinese, Japanese and Korean are in a collection. Without
  // the first code, Windows gives tables with the wrong places.
  constexpr DWORD kCollection = 0x66637474;  // "ttcf"
  for (const DWORD table : {kCollection, DWORD{0}}) {
    const DWORD size = ::GetFontData(dc.m_hDC, table, 0, nullptr, 0);
    if (size != GDI_ERROR && size > 0) {
      out.resize(size);
      if (::GetFontData(dc.m_hDC, table, 0, out.data(), size) == size) {
        break;
      }
      out.clear();
    }
  }
  dc.SelectObject(old);
  return out;
}

}  // namespace openpcomm
