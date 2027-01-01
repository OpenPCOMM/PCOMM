// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/print_layout.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

// A line has 80 characters or more, and the font is not larger than the one
// of a usual printer.
constexpr int kMinColumns = 80, kMaxColumns = 132;
constexpr int kMaxPitch = kInch / 10, kMaxHeight = kInch / 6;

/// Return true if a line has no visible character.
bool is_empty(const std::vector<PrintRun>& line) {
  return std::ranges::all_of(line, [](const PrintRun& run) {
    return !run.style.reverse && !run.style.underline && run.text.find_first_not_of(U' ') == std::u32string::npos;
  });
}

}  // namespace

PrintGrid PrintGrid::make(const PageSetup& setup, PaperSize paper, int columns, int lines) {
  PrintGrid out;
  out.paper = paper;
  const int margin = setup.margin * kInch / 1000;
  const int width = std::max(paper.width - 2 * margin, kInch / 2);
  const int height = std::max(paper.height - 2 * margin, kInch / 2);
  out.left = (paper.width - width) / 2;
  out.top = (paper.height - height) / 2;

  const int wanted = setup.columns > 0 ? setup.columns : std::clamp(columns, kMinColumns, kMaxColumns);
  const int fixed_lines = setup.lines > 0 ? setup.lines : lines;
  out.pitch = setup.characters_per_inch > 0 ? kInch / setup.characters_per_inch : std::min(width / wanted, kMaxPitch);
  // A usual font is 5/3 as high as the width of its characters.
  out.height = setup.lines_per_inch > 0 ? kInch / setup.lines_per_inch : std::min(out.pitch * 5 / 3, kMaxHeight);
  if (fixed_lines > 0 && setup.lines_per_inch == 0) {
    out.height = std::min(out.height, height / fixed_lines);
  }
  out.pitch = std::max(out.pitch, 1);
  out.height = std::max(out.height, 1);
  if (setup.characters_per_inch == 0) {
    out.pitch = std::min(out.pitch, std::max(out.height * 3 / 5, 1));
  }
  // The text must not go over the edge of the paper.
  out.columns = std::clamp(width / out.pitch, 1, wanted);
  out.lines = std::max(height / out.height, 1);
  if (setup.lines > 0) {
    out.lines = std::min(out.lines, setup.lines);
  }
  return out;
}

PrintScreen::PrintScreen(const Screen& screen, const Block& block, const Palette& palette) {
  std::vector<DisplayCell> cells(static_cast<std::size_t>(screen.size()));
  screen.render(cells);
  const auto in_color = [&palette](Color color) { return to_rgb(color, palette); };
  const int first = std::max(block.column, 0), end = std::min(block.column + block.columns, screen.columns());
  columns_ = end - first;
  for (int row = std::max(block.row, 0); row < std::min(block.row + block.rows, screen.rows()); ++row) {
    std::vector<PrintRun>& line = lines_.emplace_back();
    const DisplayCell* const source = &cells[static_cast<std::size_t>(row) * screen.columns()];
    // A large character uses two places on the screen and on the paper.
    const int scale = source->line == LineSize::Normal ? 1 : 2;
    for (int column = first / scale; column < (end + scale - 1) / scale;) {
      const DisplayCell& cell = source[column];
      PrintStyle style{cell.bold || cell.intense, cell.underline, cell.reverse, scale == 2, in_color(cell.foreground)};
      // The top half of a double height already prints the characters.
      const char32_t character = cell.line == LineSize::DoubleBottom ? U' ' : cell.character;
      const int width = scale * (cell.wide ? 2 : 1);
      const int at = column * scale - first;
      const bool joins = !line.empty() && width == 1 && line.back().pitch == 1 && line.back().style == style;
      if (!joins) {
        line.push_back({at, 0, width, 1, style, {}});
      }
      line.back().text.push_back(character);
      column += cell.wide ? 2 : 1;
    }
  }
}

std::vector<std::vector<PrintRun>> PrintScreen::lines(const PageSetup& setup) const {
  std::vector<std::vector<PrintRun>> out;
  for (const auto& line : lines_) {
    if (setup.skip_empty && is_empty(line)) {
      continue;
    }
    out.push_back(line);
    for (PrintRun& run : out.back()) {
      // White text needs a dark background. On paper it is black.
      if (!setup.color || run.style.color == 0xffffff) {
        run.style.color = 0;
      }
    }
  }
  return out;
}

std::vector<PrintPage> print_screens(std::span<const PrintScreen> screens, const PageSetup& setup, PaperSize paper) {
  // All screens have the same size of characters.
  std::vector<std::vector<std::vector<PrintRun>>> copies;
  int columns = 0;
  std::size_t longest = 0;
  for (const PrintScreen& screen : screens) {
    copies.push_back(screen.lines(setup));
    columns = std::max(columns, screen.columns());
    longest = std::max(longest, copies.back().size());
  }
  const int on_page = std::clamp(setup.screens, 1, PageSetup::kMaxScreens);
  const int needed = on_page * static_cast<int>(longest) + on_page - 1;
  const PrintGrid grid = PrintGrid::make(setup, paper, columns, needed);

  std::vector<PrintPage> out;
  int line = 0, count = 0;
  const auto new_page = [&] {
    out.push_back(grid.page());
    line = count = 0;
  };
  for (auto& copy : copies) {
    const int size = static_cast<int>(copy.size());
    if (out.empty() || count == on_page || line + 1 + size > grid.lines) {
      new_page();
    } else {
      ++line;
    }
    ++count;
    for (auto& runs : copy) {
      if (line == grid.lines) {
        new_page();
        count = 1;
      }
      for (PrintRun& run : runs) {
        if (run.x >= grid.columns) {
          break;
        }
        PrintRun place = grid.run(run.x, line);
        place.pitch = run.pitch * grid.pitch;
        place.style = run.style;
        place.text = std::move(run.text);
        place.text.resize(std::min<std::size_t>(place.text.size(), (grid.columns - run.x + run.pitch - 1) / run.pitch));
        out.back().runs.push_back(std::move(place));
      }
      ++line;
    }
  }
  return out;
}

PrintPage print_picture(PrintPicture picture, const PageSetup& setup, PaperSize paper, int divisor) {
  PrintPage out = PrintGrid::make(setup, paper, 0, 0).page();
  picture.x = out.left;
  picture.y = out.top;
  picture.width = (paper.width - 2 * out.left) / divisor;
  picture.height = (paper.height - 2 * out.top) / divisor;
  // The pixels stay squares.
  if (const int columns = std::max(picture.columns, 1), rows = std::max(picture.rows, 1);
      picture.width / columns * rows > picture.height) {
    picture.width = picture.height * columns / rows;
  } else {
    picture.height = picture.width * rows / columns;
  }
  out.pictures.push_back(std::move(picture));
  return out;
}

std::vector<PrintPage> print_pages(const PrintText& text, const PageSetup& setup, PaperSize paper) {
  const PrintGrid grid = PrintGrid::make(setup, paper, text.width(), 0);
  std::vector<PrintPage> out;
  for (const PrintText::Page& page : text.pages(grid.columns, grid.lines)) {
    out.push_back(grid.page());
    int line = 0;
    for (const std::u32string& characters : page) {
      if (!characters.empty()) {
        out.back().runs.push_back(grid.run(0, line));
        out.back().runs.back().text = characters;
      }
      ++line;
    }
  }
  return out;
}

}  // namespace openpcomm
