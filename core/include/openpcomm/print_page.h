// SPDX-License-Identifier: AGPL-3.0-only
// Printed pages: text at its place on paper. Each source of a print job makes
// these pages, and each output writes them: a printer, a PDF file or text.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The unit of all lengths on paper: 1/1440 inch.
inline constexpr int kInch = 1440;

/// The size of a sheet of paper.
struct PaperSize {
  int width = kInch * 17 / 2;  ///< The initial value is the size Letter.
  int height = kInch * 11;
  bool continuous = false;  ///< True for forms in a printer that gets them from the host, and not for sheets.

  /// Return the same paper with the long side at the top, or at the left.
  PaperSize landscape(bool wide) const {
    return (width > height) == wide || width == height ? *this : PaperSize{height, width, continuous};
  }
  bool operator==(const PaperSize&) const = default;
};

/// How a printed character looks.
struct PrintStyle {
  bool bold = false;
  bool underline = false;
  bool reverse = false;     ///< White text on the color.
  bool stretched = false;   ///< The character fills a place with a double width.
  std::uint32_t color = 0;  ///< Red, green and blue as 0xRRGGBB. 0 is black.

  bool operator==(const PrintStyle&) const = default;
};

/// Characters side by side on paper.
struct PrintRun {
  int x = 0;       ///< The left side of the first character.
  int y = 0;       ///< The top of the line.
  int pitch = kInch / 10;  ///< The width of one character.
  int height = kInch / 6;  ///< The distance to the next line.
  PrintStyle style;
  std::u32string text;
  /// Bytes that go to the printer without a change. Then there is no text.
  /// Only an output for a printer definition file uses them.
  Bytes data{};
  bool wide = false;  ///< True if each character uses two columns of the text.

  bool operator==(const PrintRun&) const = default;
};

/// Return the size of the font that fits the places of a run. A usual font
/// has characters that are 3/5 as wide as its size.
inline int font_size(const PrintRun& run) {
  const int pitch = run.style.stretched ? run.pitch / 2 : run.pitch;
  return pitch * 5 / 3 < run.height ? pitch * 5 / 3 : run.height;
}

/// A picture on paper.
struct PrintPicture {
  int x = 0;
  int y = 0;
  int width = 0;   ///< The size on the paper.
  int height = 0;
  int columns = 0;  ///< The size in pixels.
  int rows = 0;
  /// The pixels from the top left, as 0xRRGGBB.
  std::vector<std::uint32_t> pixels;

  bool operator==(const PrintPicture&) const = default;
};

/// One printed page.
struct PrintPage {
  PaperSize paper;
  int left = 0;  ///< The left side of the first column.
  int top = 0;   ///< The top of the first line.
  std::vector<PrintRun> runs;
  std::vector<PrintPicture> pictures{};
  int drawer = 0;  ///< The number of the paper drawer, or 0 for the usual one.

  bool operator==(const PrintPage&) const = default;
};

/// A complete print job.
struct PrintDocument {
  std::string title;  ///< The name of the job, in UTF-8.
  std::vector<PrintPage> pages;
};

/// The base class of the outputs that give a file, or bytes for a printer.
class PrintOutput {
 public:
  virtual ~PrintOutput() = default;
  /// Return the content of the file.
  /// @param document  The pages.
  virtual std::string write(const PrintDocument& document) const = 0;
};

/// Writes the pages as text in UTF-8. Each line ends with CR LF, and a form
/// feed is between two pages. Pictures are not in the text.
class TextOutput : public PrintOutput {
 public:
  std::string write(const PrintDocument& document) const override;
};

}  // namespace openpcomm
