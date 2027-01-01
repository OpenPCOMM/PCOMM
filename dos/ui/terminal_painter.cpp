// SPDX-License-Identifier: AGPL-3.0-only
#include "terminal_painter.h"

#include <algorithm>
#include <cstdio>

#include "cp437.h"
#include "openpcomm/oia.h"

namespace openpcomm::dos {

namespace {

/// Move the visible part so that it contains the cursor.
/// @param first    The first visible row or column.
/// @param cursor   The row or column of the cursor.
/// @param visible  The number of visible rows or columns.
/// @param total    The number of all rows or columns.
int follow(int first, int cursor, int visible, int total) {
  // Move a quarter of the display, thus the picture does not move for each
  // character.
  const int margin = visible / 4;
  if (cursor < first) {
    first = cursor - margin;
  } else if (cursor >= first + visible) {
    first = cursor - visible + 1 + margin;
  }
  return std::clamp(first, 0, std::max(total - visible, 0));
}

}  // namespace

void TerminalPainter::set_appearance(const Appearance& appearance) {
  colors_ = ColorMap(appearance.colors);
  cursor_ = appearance.cursor;
  clear();
}

/// Change a cell of a session to a character of the text mode.
TextCell TerminalPainter::cell(const DisplayCell& source, bool show_blink) {
  TextCell out{to_cp437(source.character), colors_.attribute(source)};
  // A VGA display has no underline in color. An empty input field gets a
  // line of "_" characters, and text in the field stays as it is.
  if (source.underline && out.character == ' ') {
    out.character = '_';
  }
  if (source.blink) {
    has_blink_ = true;
    if (!show_blink) {
      out.character = ' ';
    }
  }
  return out;
}

/// Change the cells of the screen that are different from the last picture.
/// A slow computer needs this, because it makes a picture for each key.
void TerminalPainter::convert(const Screen& screen, bool show_blink) {
  const std::vector<CellRun> runs = image_.update(screen);
  const int columns = image_.columns();
  const auto convert_cells = [&](int row, int column, int length) {
    for (int end = column + length; column < end; ++column) {
      cells_[static_cast<std::size_t>(row) * columns + column] = cell(image_.at(row, column), show_blink);
    }
  };
  const bool new_blink = has_blink_ && blink_shown_ != show_blink;
  blink_shown_ = show_blink;
  if (new_blink || cells_.size() != static_cast<std::size_t>(screen.size())) {
    cells_.resize(static_cast<std::size_t>(screen.size()));
    has_blink_ = false;
    for (int row = 0; row < screen.rows(); ++row) {
      convert_cells(row, 0, columns);
    }
    return;
  }
  for (const CellRun& run : runs) {
    convert_cells(run.row, run.column, run.length);
  }
}

std::optional<Cursor> TerminalPainter::draw(Surface& surface, const Session& session, char letter,
                                            const std::string& status, bool show_blink) {
  const Screen& screen = session.screen();
  convert(screen, show_blink);
  const int place = screen.shown(screen.cursor());
  const int row = place / screen.columns(), column = place % screen.columns();
  visible_rows_ = std::min(surface.rows() - 1, screen.rows());
  visible_columns_ = std::min(surface.columns(), screen.columns());
  first_row_ = follow(first_row_, row, visible_rows_, screen.rows());
  first_column_ = follow(first_column_, column, visible_columns_, screen.columns());

  const std::uint8_t empty = static_cast<std::uint8_t>(colors_.code(Color::Neutral) * 0x11);
  surface.fill({0, visible_columns_, surface.rows(), surface.columns() - visible_columns_}, {' ', empty});
  surface.fill({visible_rows_, 0, surface.rows() - visible_rows_, visible_columns_}, {' ', empty});
  for (int y = 0; y < visible_rows_; ++y) {
    const auto row_start = static_cast<std::size_t>(first_row_ + y) * screen.columns() + first_column_;
    surface.copy(y, 0, std::span(cells_).subspan(row_start, static_cast<std::size_t>(visible_columns_)));
  }

  const OperatorInfo info = session.info();
  const int oia = surface.rows() - 1;
  const std::uint8_t color = static_cast<std::uint8_t>(colors_.code(Color::Neutral) << 4 | colors_.code(Color::Turquoise));
  char numbers[16];
  const int length = std::snprintf(numbers, sizeof numbers, "%02d/%03d", info.row, info.column);
  surface.fill({oia, 0, 1, surface.columns()}, {' ', color});
  surface.put(oia, 0, {static_cast<std::uint8_t>(letter), color});
  surface.text(oia, 2, status.empty() ? oia_text(info, session.keyboard()) : status, color,
               surface.columns() - length - 4);
  surface.text(oia, surface.columns() - length - 1, numbers, color);
  return Cursor{row - first_row_, column - first_column_, cursor_};
}

std::optional<int> TerminalPainter::position(int row, int column) const {
  if (!Rect{0, 0, visible_rows_, visible_columns_}.contains(row, column)) {
    return std::nullopt;
  }
  return (first_row_ + row) * image_.columns() + first_column_ + column;
}

}  // namespace openpcomm::dos
