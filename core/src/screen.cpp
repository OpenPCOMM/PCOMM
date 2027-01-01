// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen.h"

#include <utility>

namespace openpcomm {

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
