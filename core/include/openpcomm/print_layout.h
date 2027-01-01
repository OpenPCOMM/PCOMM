// SPDX-License-Identifier: AGPL-3.0-only
// Puts lines of characters on pages: screens, and the text of a VT host.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openpcomm/print_page.h"
#include "openpcomm/print_text.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// The page setup of a session.
struct PageSetup {
  PaperSize paper;         ///< The paper of a PDF file. A printer has its own paper.
  bool landscape = false;  ///< The long side of the paper is at the top.
  int margin = 500;        ///< The space at each side of the paper, in 1/1000 inch.
  std::string font = "Courier New";
  // The value 0 is automatic: the text then gets the best size for the paper.
  int characters_per_inch = 0;  ///< 1 to 40.
  int lines_per_inch = 0;       ///< 1 to 40.
  int columns = 0;              ///< The characters in one line, 1 to 255.
  int lines = 0;                ///< The lines on one page, 1 to 255.
  // These settings are only for a screen.
  int screens = 1;           ///< The largest number of screens on one page.
  bool skip_empty = false;   ///< Do not print the empty lines of a screen.
  bool color = false;        ///< Print the colors of the screen.

  /// The largest number of screens on one page.
  static constexpr int kMaxScreens = 8;

  bool operator==(const PageSetup&) const = default;
};

/// The places for the characters on one page.
struct PrintGrid {
  PaperSize paper;
  int left = 0;
  int top = 0;
  int pitch = 0;   ///< The width of one character.
  int height = 0;  ///< The distance between two lines.
  int columns = 0;
  int lines = 0;

  /// Return the grid for a page setup.
  /// @param setup    The page setup.
  /// @param paper    The paper of the output.
  /// @param columns  The number of characters in the longest line.
  /// @param lines    The number of lines that must be on one page, or 0 if
  ///                 they can continue on the next page.
  static PrintGrid make(const PageSetup& setup, PaperSize paper, int columns, int lines);

  /// Return a page without text.
  PrintPage page() const { return {paper, left, top, {}}; }
  /// Return characters at a place on the page.
  /// @param column  The column of the first character, from 0.
  /// @param line    The line, from 0.
  PrintRun run(int column, int line) const {
    return {left + column * pitch, top + line * height, pitch, height, {}, {}};
  }
};

/// One line of a screen.
struct PrintLine {
  /// The characters with the same style side by side. The member x is the
  /// column, and the member y is 0.
  std::vector<PrintRun> runs;
  /// The pictures behind the characters. The place and the size are in cells.
  std::vector<PrintPicture> pictures;
};

/// A copy of a screen, ready to print.
class PrintScreen {
 public:
  using Palette = std::array<std::uint32_t, kColorCount>;

  /// @param screen   The screen.
  /// @param block    The part to print.
  /// @param palette  The values of the colors with names.
  PrintScreen(const Screen& screen, const Block& block, const Palette& palette);
  /// Copy the full screen.
  PrintScreen(const Screen& screen, const Palette& palette)
      : PrintScreen(screen, Block{0, 0, screen.rows(), screen.columns()}, palette) {}

  /// Return the number of characters in a line.
  int columns() const { return columns_; }
  /// Return the lines.
  /// @param setup  The settings for the empty lines and for the colors.
  std::vector<PrintLine> lines(const PageSetup& setup) const;

 private:
  int columns_ = 0;
  std::vector<PrintLine> lines_;
};

/// Return the pages for copies of screens. A screen stays on one page if the
/// page is large enough. An empty line is between two screens.
/// @param screens  The screens, in the order on the paper.
/// @param setup    The page setup.
/// @param paper    The paper of the output.
std::vector<PrintPage> print_screens(std::span<const PrintScreen> screens, const PageSetup& setup, PaperSize paper);

/// Return the page for a picture.
/// @param picture  The pixels and their number. The function sets the place.
/// @param setup    The page setup.
/// @param paper    The paper of the output.
/// @param divisor  The picture is 1/divisor as large as the space on the paper.
PrintPage print_picture(PrintPicture picture, const PageSetup& setup, PaperSize paper, int divisor);

/// Return the pages for the text of a VT host.
/// @param text   The text.
/// @param setup  The page setup.
/// @param paper  The paper of the output.
std::vector<PrintPage> print_pages(const PrintText& text, const PageSetup& setup, PaperSize paper);

}  // namespace openpcomm
