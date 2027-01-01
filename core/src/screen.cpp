// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen.h"

#include <algorithm>
#include <utility>

#include "openpcomm/utf8.h"

namespace openpcomm {

std::string Screen::text() const {
  std::vector<DisplayCell> cells(static_cast<std::size_t>(size()));
  render(cells);
  std::string out;
  for (int row = 0; row < rows(); ++row) {
    const DisplayCell* const line = &cells[static_cast<std::size_t>(row) * columns()];
    const int shown = line->line == LineSize::Normal ? columns() : (columns() + 1) / 2;
    const std::size_t start = out.size();
    for (int column = 0; column < shown; column += line[column].wide ? 2 : 1) {
      append_utf8(out, line[column].character);
    }
    out.resize(std::max(out.find_last_not_of(' ') + 1, start));
    out += "\r\n";
  }
  const std::size_t last = out.find_last_not_of("\r\n");
  out.resize(last == std::string::npos ? 0 : out.find('\n', last) + 1);
  return out;
}

std::vector<CellRun> ScreenImage::update(const Screen& screen) {
  scratch_.assign(screen.size(), DisplayCell{});
  screen.render(scratch_);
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
