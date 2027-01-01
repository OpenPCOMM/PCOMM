// SPDX-License-Identifier: AGPL-3.0-only
// The formats come from public documents: the OpenOffice.org documentation
// of the Excel file format for BIFF3, and the common description of SYLK.
#include "openpcomm/table.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return true for a character that draws the lines of a table.
bool is_line(char32_t character) {
  return (character >= 0x2500 && character <= 0x257f) || std::u32string_view(U"+-=|_\u00a6").find(character) != std::u32string_view::npos;
}

/// Return true for a character that can be between two columns.
bool is_vertical(char32_t character) {
  return character == U'|' || character == U'\u00a6' || (character >= 0x2500 && character <= 0x257f);
}

/// Return true if a row only draws a line of a table.
bool is_line_row(std::u32string_view row) {
  const auto blanks = std::ranges::count(row, U' '), lines = std::ranges::count_if(row, is_line);
  return lines > 1 && blanks + lines == std::ssize(row);
}

/// Return a text in UTF-8 without the spaces at its two ends.
std::string trimmed(std::u32string_view text) {
  std::string out;
  const auto first = text.find_first_not_of(U' ');
  if (first != text.npos) {
    for (const char32_t character : text.substr(first, text.find_last_not_of(U' ') + 1 - first)) {
      append_utf8(out, character);
    }
  }
  return out;
}

/// A column of a table: its first position and the one after its end.
using Span = std::pair<std::size_t, std::size_t>;

/// Return a part of a row. The row can be shorter.
std::u32string_view part(std::u32string_view row, Span span) {
  return span.first < row.size() ? row.substr(span.first, span.second - span.first) : std::u32string_view();
}

/// Return true if a column has only numbers.
bool is_numeric(const std::vector<std::u32string>& rows, Span span) {
  return std::ranges::all_of(rows, [span](std::u32string_view row) {
    const std::string text = trimmed(part(row, span));
    return text.empty() || to_number(text);
  });
}

/// Find the columns of a table.
/// @param rows  The rows, without the ones that only draw a line.
std::vector<Span> find_columns(const std::vector<std::u32string>& rows) {
  std::size_t width = 0;
  for (const auto& row : rows) {
    width = std::max(width, row.size());
  }
  std::vector<Span> out;
  std::size_t gap = 0;  // The number of empty positions before this one.
  const auto is_empty = [&](std::size_t at) {
    return std::ranges::all_of(
        rows, [at](const auto& row) { return at >= row.size() || row[at] == U' ' || is_vertical(row[at]); });
  };
  for (std::size_t at = 0; at < width; ++at) {
    if (is_empty(at)) {
      ++gap;
      continue;
    }
    if (out.empty() || gap > 0) {
      out.emplace_back(at, at);
    }
    out.back().second = at + 1;
    // One empty position can be a space between two words. It is the end of a
    // column if it is next to numbers. Look when the column is complete.
    const bool complete = at + 1 == width || is_empty(at + 1);
    if (complete && out.size() > 1 && out.back().first - out[out.size() - 2].second == 1) {
      const Span last = out.back(), before = out[out.size() - 2];
      const bool has_line = std::ranges::any_of(rows, [&](const auto& row) {
        return before.second < row.size() && row[before.second] != U' ';
      });
      if (!has_line && !is_numeric(rows, last) && !is_numeric(rows, before)) {
        out.pop_back();
        out.back().second = last.second;
      }
    }
    gap = 0;
  }
  return out;
}

/// Change UTF-8 text into Latin-1.
/// @return False if a character is not in it.
bool to_latin1(std::string_view text, std::string& out) {
  while (!text.empty()) {
    const char32_t character = take_utf8(text);
    if (character > 0xff) {
      return false;
    }
    out.push_back(static_cast<char>(character));
  }
  return true;
}

/// Add a 16-bit number, low byte first.
void append_low16(Bytes& out, std::size_t value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}

/// Add a record of BIFF.
void append_record(Bytes& out, int type, const Bytes& data) {
  append_low16(out, static_cast<std::size_t>(type));
  append_low16(out, data.size());
  append(out, data);
}

}  // namespace

std::optional<double> to_number(std::string_view text) {
  bool negative = false;
  const auto take = [&text](std::string_view start) {
    const bool found = text.starts_with(start);
    text.remove_prefix(found ? start.size() : 0);
    return found;
  };
  const auto take_sign = [&] {
    const bool minus = take("-");
    negative = negative || minus;
    return minus || take("+");
  };
  const bool sign = take_sign();
  for (const std::string_view currency : {"$", "\xc2\xa3", "\xc2\xa5", "\xe2\x82\xac"}) {
    if (take(currency)) {
      break;
    }
  }
  if (!sign && !take_sign() && text.ends_with('-')) {
    negative = true;
    text.remove_suffix(1);
  }
  const std::size_t point = std::min(text.find('.'), text.size());
  std::string digits;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == ',' && i > 0 && i < point && (point - i) % 4 == 0) {
      continue;  // The comma is between thousands.
    }
    if ((text[i] < '0' || text[i] > '9') && i != point) {
      return std::nullopt;
    }
    digits += text[i];
  }
  // A number of a part or an account can start with 0. It is a text.
  constexpr std::size_t kMaxDigits = 15;
  const bool has_zeros = digits.size() > 1 && digits[0] == '0' && digits[1] != '.';
  if (digits.empty() || digits == "." || has_zeros || digits.size() > kMaxDigits + (point < text.size())) {
    return std::nullopt;
  }
  const double value = std::strtod(digits.c_str(), nullptr);
  return negative ? -value : value;
}

Table make_table(const std::vector<std::u32string>& lines, const TableRules& rules) {
  std::vector<std::u32string> rows = lines;
  if (rules.skip_rules) {
    std::erase_if(rows, is_line_row);
  }
  std::vector<Span> columns;
  if (!rules.split) {
    columns.emplace_back(0, std::u32string::npos);
  } else {
    columns = find_columns(rows);
  }
  Table out;
  for (const auto& row : rows) {
    auto& cells = out.emplace_back();
    for (const Span& column : columns) {
      const std::string text = trimmed(part(row, column));
      const auto number = rules.numbers && rules.split ? to_number(text) : std::nullopt;
      cells.push_back(number ? TableCell(*number) : text.empty() ? TableCell() : TableCell(text));
    }
  }
  return out;
}

std::string to_sylk(const Table& table) {
  std::string out = "ID;POpenPCOMM\r\n";
  for (std::size_t row = 0; row < table.size(); ++row) {
    for (std::size_t column = 0; column < table[row].size(); ++column) {
      const TableCell& cell = table[row][column];
      if (cell == TableCell()) {
        continue;
      }
      out += "C;Y" + std::to_string(row + 1) + ";X" + std::to_string(column + 1) + ";K";
      if (const double* number = std::get_if<double>(&cell)) {
        char digits[32];
        std::snprintf(digits, sizeof digits, "%.15g", *number);
        out += digits;
      } else {
        std::string text;
        if (!to_latin1(std::get<std::string>(cell), text)) {
          return {};
        }
        out += '"';
        for (const char character : text) {
          // These two characters have a function in the format.
          out.append(character == ';' || character == '"' ? 2 : 1, character);
        }
        out += '"';
      }
      out += "\r\n";
    }
  }
  return out + "E\r\n";
}

Bytes to_biff3(const Table& table) {
  enum Record { kNumber = 0x0203, kLabel = 0x0204, kStart = 0x0209, kSize = 0x0200, kCodePage = 0x0042, kEnd = 0x000a };
  constexpr int kWorksheet = 0x10, kLatin1 = 0x8001;
  constexpr std::size_t kMaxLabel = 255;
  Bytes out;
  append_record(out, kStart, {3, 0, kWorksheet, 0, 0, 0});
  append_record(out, kCodePage, {kLatin1 & 0xff, kLatin1 >> 8});
  Bytes size;
  for (const std::size_t value : {std::size_t{0}, table.size(), std::size_t{0}, table.empty() ? 0 : table[0].size(),
                                  std::size_t{0}}) {
    append_low16(size, value);
  }
  append_record(out, kSize, size);
  for (std::size_t row = 0; row < table.size(); ++row) {
    for (std::size_t column = 0; column < table[row].size(); ++column) {
      const TableCell& cell = table[row][column];
      if (cell == TableCell()) {
        continue;
      }
      Bytes data;
      append_low16(data, row);
      append_low16(data, column);
      append_low16(data, 0);  // The usual format.
      if (const double* number = std::get_if<double>(&cell)) {
        const auto bits = std::bit_cast<std::uint64_t>(*number);
        for (int shift = 0; shift < 64; shift += 8) {
          data.push_back(static_cast<std::uint8_t>(bits >> shift));
        }
        append_record(out, kNumber, data);
      } else {
        std::string text;
        if (!to_latin1(std::get<std::string>(cell), text)) {
          return {};
        }
        text.resize(std::min(text.size(), kMaxLabel));
        append_low16(data, text.size());
        data.insert(data.end(), text.begin(), text.end());
        append_record(out, kLabel, data);
      }
    }
  }
  append_record(out, kEnd, {});
  return out;
}

}  // namespace openpcomm
