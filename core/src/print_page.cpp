// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/print_page.h"

#include <algorithm>
#include <map>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// The place of the second column of a wide character. It is not in the text.
constexpr char32_t kSecondColumn = 0;

/// Write one page as lines.
/// @param page  The page.
/// @param out   The text that the function adds the lines to.
void write_lines(const PrintPage& page, std::string& out) {
  // The key is the top of the line. The printer can go back to an earlier line.
  struct Line {
    std::u32string text;
    int height = 0;
  };
  std::map<int, Line> lines;
  for (const PrintRun& run : page.runs) {
    if (run.text.empty()) {
      continue;
    }
    Line& line = lines[run.y];
    line.height = std::max(line.height, run.height);
    const std::size_t step = run.wide ? 2 : 1;
    const int width = std::max(run.pitch / static_cast<int>(step), 1);
    std::size_t column = static_cast<std::size_t>(std::max((run.x - page.left + width / 2) / width, 0));
    line.text.resize(std::max(line.text.size(), column + run.text.size() * step), U' ');
    for (const char32_t c : run.text) {
      // A space on top of a character does not remove it from the paper.
      if (c != U' ') {
        line.text[column] = c;
        if (run.wide) {
          line.text[column + 1] = kSecondColumn;
        }
      }
      column += step;
    }
  }
  int expected = page.top;
  for (const auto& [y, line] : lines) {
    for (const int height = std::max(line.height, 1); expected + height / 2 < y; expected += height) {
      out += "\r\n";
    }
    for (const char32_t c : line.text.substr(0, line.text.find_last_not_of(U' ') + 1)) {
      if (c != kSecondColumn) {
        append_utf8(out, c);
      }
    }
    out += "\r\n";
    expected = y + line.height;
  }
}

}  // namespace

std::string TextOutput::write(const PrintDocument& document) const {
  std::string out;
  for (const PrintPage& page : document.pages) {
    if (&page != &document.pages.front()) {
      out += '\f';
    }
    write_lines(page, out);
  }
  return out;
}

}  // namespace openpcomm
