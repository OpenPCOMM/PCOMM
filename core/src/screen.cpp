// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen.h"

#include <algorithm>
#include <utility>

#include "openpcomm/bidi.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

Block Block::between(int row1, int column1, int row2, int column2) {
  const auto [top, bottom] = std::minmax(row1, row2);
  const auto [left, right] = std::minmax(column1, column2);
  return {top, left, bottom - top + 1, right - left + 1};
}

std::vector<std::uint32_t> CellPicture::to_rgb(std::uint32_t ink, std::uint32_t paper,
                                               std::span<const std::uint32_t, kColorCount> palette) const {
  std::vector<std::uint32_t> out(pixels.size());
  std::ranges::transform(pixels, out.begin(), [&](Color pixel) {
    return pixel == kInk ? ink : pixel == kPaper ? paper : openpcomm::to_rgb(pixel, palette);
  });
  return out;
}

CellPicture Screen::pictures(int position, int count) const {
  CellPicture out;
  for (int cell = 0; cell < count; ++cell) {
    const CellPicture part = picture(shown(position + cell));
    if (cell == 0) {
      out = CellPicture(part.columns * count, part.rows);
    }
    // All pictures of a screen have the same size.
    for (int row = 0; row < std::min(part.rows, out.rows); ++row) {
      std::copy_n(&part.pixels[static_cast<std::size_t>(row) * part.columns], part.columns,
                  &out.at(cell * part.columns, row));
    }
  }
  return out;
}

Block Screen::shown(Block block) const {
  block.column = right_to_left_ ? columns_ - block.column - block.columns : block.column;
  return block;
}

CellRun Screen::shown(CellRun run) const {
  run.column = right_to_left_ ? columns_ - run.column - run.length : run.column;
  return run;
}

void Screen::show(std::span<DisplayCell> cells) const {
  render(cells);
  const auto columns = static_cast<std::size_t>(columns_);
  if (right_to_left_) {
    for (std::size_t start = 0; start < cells.size(); start += columns) {
      std::ranges::reverse(cells.subspan(start, columns));
    }
    for (DisplayCell& cell : cells) {
      cell.character = mirrored(cell.character);
    }
  }
  // From right to left, because the shape of a letter needs the one at its
  // right.
  for (std::size_t place = cells.size(); place-- > 0;) {
    if (is_arabic(cells[place].character)) {
      const bool is_last = place % columns == columns - 1;
      cells[place].character = shown_shape(cells[place].character, is_last ? U' ' : cells[place + 1].character);
    }
  }
}

std::vector<std::u32string> Screen::characters(const Block& block) const {
  std::vector<DisplayCell> cells(static_cast<std::size_t>(size()));
  render(cells);
  std::vector<std::u32string> out;
  for (int row = std::max(block.row, 0); row < std::min(block.row + block.rows, rows()); ++row) {
    const DisplayCell* const line = &cells[static_cast<std::size_t>(row) * columns()];
    // A large character uses two places.
    const int scale = line->line == LineSize::Normal ? 1 : 2;
    const int end = (std::min(block.column + block.columns, columns()) + scale - 1) / scale;
    std::u32string& text = out.emplace_back();
    for (int column = std::max(block.column, 0) / scale; column < end; column += line[column].wide ? 2 : 1) {
      text.push_back(line[column].character);
    }
  }
  return out;
}

std::string Screen::text(const Block& block) const {
  std::string out;
  bool first = true;
  for (std::u32string& row : characters(block)) {
    if (!std::exchange(first, false)) {
      out += "\r\n";
    }
    row.resize(row.find_last_not_of(U' ') + 1);
    if (std::ranges::any_of(row, [](char32_t c) { return direction_of(c) == TextDirection::Right; })) {
      row = remove_shapes(change_order(row, right_to_left_));
    }
    for (const char32_t character : row) {
      append_utf8(out, character);
    }
  }
  return out;
}

std::string Screen::text() const {
  std::string out = text({0, 0, rows(), columns()});
  const std::size_t last = out.find_last_not_of("\r\n");
  out.resize(last == std::string::npos ? 0 : last + 1);
  return out.empty() ? out : out + "\r\n";
}

std::vector<CellRun> ScreenImage::update(const Screen& screen) {
  scratch_.assign(screen.size(), DisplayCell{});
  screen.show(scratch_);
  const bool all = columns_ != screen.columns() || cells_.size() != scratch_.size();
  columns_ = screen.columns();

  std::vector<CellRun> runs;
  for (int row = 0; row < screen.rows(); ++row) {
    const std::size_t start = static_cast<std::size_t>(row) * columns_;
    bool open = false;
    for (int column = 0; column < columns_; ++column) {
      const bool changed = all || cells_[start + column] != scratch_[start + column];
      if (changed && open) {
        ++runs.back().length;
      } else if (changed) {
        runs.push_back({row, column, 1});
      }
      open = changed;
    }
  }
  std::swap(cells_, scratch_);
  return runs;
}

}  // namespace openpcomm
