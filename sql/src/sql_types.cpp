// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sql_types.h"

#include <algorithm>

namespace openpcomm {

int SqlColumn::width() const {
  switch (kind) {
    case SqlKind::Integer: return length <= 2 ? 6 : length <= 4 ? 11 : 20;
    // The sign, the decimal point and a zero before it.
    case SqlKind::Decimal: return precision + 1 + (scale > 0 ? 1 : 0) + (scale == precision ? 1 : 0);
    case SqlKind::Float: return length <= 4 ? 15 : 24;
    case SqlKind::Date: return 10;
    case SqlKind::Time: return 8;
    case SqlKind::Timestamp: return std::max(length, 26);
    case SqlKind::Binary: return 2 * length;
    default: return length;
  }
}

std::string sql_type(const SqlColumn& column) {
  const auto with = [](const char* name, int size) { return std::string(name) + "(" + std::to_string(size) + ")"; };
  switch (column.kind) {
    case SqlKind::Integer: return column.length <= 2 ? "SMALLINT" : column.length <= 4 ? "INTEGER" : "BIGINT";
    case SqlKind::Decimal: return "DECIMAL(" + std::to_string(column.precision) + ", " + std::to_string(column.scale) + ")";
    case SqlKind::Float: return column.length <= 4 ? "REAL" : "DOUBLE";
    case SqlKind::Date: return "DATE";
    case SqlKind::Time: return "TIME";
    case SqlKind::Timestamp: return "TIMESTAMP";
    case SqlKind::Binary: return with("VARCHAR", std::max(column.length, 1)) + " FOR BIT DATA";
    default: return with("VARCHAR", std::max(column.length, 1));
  }
}

}  // namespace openpcomm
