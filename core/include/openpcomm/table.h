// SPDX-License-Identifier: AGPL-3.0-only
// Tables: text from the screen in rows and columns for a spreadsheet.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// How a block of the screen becomes a table.
struct TableRules {
  bool split = true;       ///< False puts each line in one cell.
  bool skip_rules = true;  ///< Remove the characters that draw the lines of a table.
  bool numbers = true;     ///< Change text such as $1,234.50 into a number.

  bool operator==(const TableRules&) const = default;
};

/// A cell: nothing, a number or a text in UTF-8.
using TableCell = std::variant<std::monostate, double, std::string>;
/// The cells of each row. All rows have the same number of cells.
using Table = std::vector<std::vector<TableCell>>;

/// Find the columns in lines of text. A column ends where all lines have a
/// space or a vertical line.
/// @param lines  The characters of each row, from Screen::characters().
Table make_table(const std::vector<std::u32string>& lines, const TableRules& rules = {});
/// Return the number that a text shows, for example -12.5 for 12.50-.
/// @return No value if the text is not a number, or if a number would lose
///         characters, for example the zeros of 00123.
std::optional<double> to_number(std::string_view text);

/// Write a table in the SYLK format.
/// @return An empty text if a character is not in Latin-1.
std::string to_sylk(const Table& table);
/// Write a table as a worksheet of Excel 3 (BIFF3).
/// @return No bytes if a character is not in Latin-1.
Bytes to_biff3(const Table& table);

}  // namespace openpcomm
