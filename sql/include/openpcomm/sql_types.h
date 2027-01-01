// SPDX-License-Identifier: AGPL-3.0-only
// Columns and values of an SQL table.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace openpcomm {

/// What the values of a column are.
enum class SqlKind {
  Text,
  Integer,
  Decimal,  ///< A number with a fixed number of digits.
  Float,
  Date,
  Time,
  Timestamp,
  Binary,
  Other,  ///< A type that the program cannot transfer.
};

/// A column of a table or of a result.
struct SqlColumn {
  std::string name;
  std::string label = {};  ///< The column heading, or an empty text.
  SqlKind kind = SqlKind::Text;
  int length = 0;     ///< The largest length of text in characters, or the bytes of a number.
  int precision = 0;  ///< The number of digits of a decimal number.
  int scale = 0;      ///< The digits after the decimal point.
  bool nullable = true;

  bool operator==(const SqlColumn&) const = default;

  /// Return true for a number.
  bool numeric() const { return kind == SqlKind::Integer || kind == SqlKind::Decimal || kind == SqlKind::Float; }
  /// Return the largest number of characters of a value.
  int width() const;
};

/// A value as UTF-8 text. A number has a decimal point, and bytes are
/// hexadecimal digits. No value is the SQL value NULL.
using SqlValue = std::optional<std::string>;
using SqlRow = std::vector<SqlValue>;

/// Return the type of a column for the statement CREATE TABLE.
std::string sql_type(const SqlColumn& column);

}  // namespace openpcomm
