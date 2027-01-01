// SPDX-License-Identifier: AGPL-3.0-only
// The settings of a transfer between a table of Db2 for i and a file.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/ini_file.h"
#include "openpcomm/sql_types.h"
#include "openpcomm/table_file.h"

namespace openpcomm {

/// What to do with the rows that the table already has.
enum class TableAction : std::uint8_t {
  Add,      ///< Add the new rows.
  Replace,  ///< Delete the old rows first.
  Create,   ///< Make a new table from the types in the file.
};

/// The name of a table, with its library and its member.
struct TableName {
  std::string library;  ///< Empty for the library list or the name of the user.
  std::string table;
  std::string member;   ///< Empty for the first member.

  bool operator==(const TableName&) const = default;

  /// Read a name such as LIBRARY/FILE(MEMBER) or LIBRARY.TABLE.
  static TableName parse(const std::string& text);
  /// Return the name for a statement, without the member.
  std::string sql() const;
};

/// The settings of a transfer. The password is not one of them.
struct DataRequest {
  static constexpr int kPort = 446;
  static constexpr int kSecurePort = 448;

  std::string host;
  int port = kSecurePort;
  bool secure = true;
  std::string trusted_certificate;  ///< Refer to TlsSettings.
  std::string database;
  std::string user;
  std::string collection = "QGPL";  ///< The library for the package of this program.

  std::string table;    ///< Refer to TableName::parse().
  std::string columns;  ///< The columns or expressions, or an empty text for all columns.
  std::string where;
  std::string order;
  int most_rows = 0;  ///< The largest number of rows, or zero for all.
  std::string sql;    ///< A complete statement, in the place of the texts above.
  /// The CCSID for columns with CCSID 65535, which the system does not
  /// change, or 65535 to get hexadecimal digits.
  int binary_ccsid = 37;

  std::string file;  ///< The path.
  TableFileOptions format;
  TableAction action = TableAction::Add;

  bool operator==(const DataRequest&) const = default;

  /// Read the settings from a section of a file.
  void read(const IniFile& ini);
  /// Write the settings.
  void write(IniFile& ini) const;

  /// Return the statement that the program must do first to get a member
  /// that is not the first one, or an empty text.
  std::string alias_statement() const;
  /// Return the name of the table for the statements.
  std::string table_sql() const;
  /// Return the statement that gets the rows.
  std::string select() const;
  /// Return the statement that adds a row.
  /// @param columns  The columns.
  std::string insert(const std::vector<SqlColumn>& columns) const;
  /// Return the statement that makes the table.
  std::string create(const std::vector<SqlColumn>& columns) const;
};

/// Return a name for a statement. A name with special characters gets
/// quotation marks.
std::string sql_name(const std::string& name);

}  // namespace openpcomm
