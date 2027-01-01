// SPDX-License-Identifier: AGPL-3.0-only
// Files with a table: for spreadsheets and for other programs.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/sql_types.h"
#include "openpcomm/transfer.h"
#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// The types of files.
enum class TableFormat : std::uint8_t {
  Csv,    ///< Text with a separator, and quotation marks where necessary.
  Tab,    ///< The same with the tab character.
  Fixed,  ///< Text in which each column has a fixed width.
  Dif,    ///< Data Interchange Format.
  Xlsx,   ///< Office Open XML, for Excel 2007 and later. Only to write.
};

/// The settings of a file.
struct TableFileOptions {
  TableFormat format = TableFormat::Csv;
  bool header = true;  ///< True if the first row has the names of the columns.
  int code_page = PcCodePage::kUtf8;
  char separator = ',';  ///< For Csv.
  char decimal = '.';    ///< The decimal point of the numbers.

  bool operator==(const TableFileOptions&) const = default;
};

/// Writes a table to a file.
class TableWriter {
 public:
  /// Make the writer for a format.
  /// @param options  The settings.
  /// @param file     The file. It must live longer than the writer.
  static std::unique_ptr<TableWriter> make(const TableFileOptions& options, TransferFile& file);
  TableWriter(const TableFileOptions& options, TransferFile& file);
  virtual ~TableWriter() = default;

  /// Write the start. Call it one time, before the first row.
  void begin(const std::vector<SqlColumn>& columns);
  /// Write a row.
  void row(const SqlRow& values);
  /// Write the end.
  /// @return False if there was an error. Refer to error().
  bool end();
  /// Return the cause of an error, or an empty text.
  const std::string& error() const { return error_; }

 protected:
  virtual void write_start() {}
  virtual void write_row(const SqlRow& values) = 0;
  virtual void write_end() {}

  /// Add UTF-8 text to the file, in the code page of the file.
  void put(std::string_view text);
  /// Add bytes to the file.
  void put_bytes(ByteView data);
  /// Return the names of the columns as a row.
  SqlRow names() const;
  /// Return a value with the decimal point of the file.
  std::string local_value(const SqlColumn& column, const std::string& value) const;

  TableFileOptions options_;
  std::vector<SqlColumn> columns_;
  std::string error_;

 private:
  void flush();

  TransferFile& file_;
  const PcCodePage& page_;
  Bytes buffer_;
};

/// Reads a table from a file.
class TableReader {
 public:
  /// Make the reader for a format.
  /// @param options  The settings.
  /// @param columns  The columns. Only files with a fixed width need them.
  /// @param file     The file. It must live longer than the reader.
  /// @return A null pointer if the program cannot read the format.
  static std::unique_ptr<TableReader> make(const TableFileOptions& options, const std::vector<SqlColumn>& columns,
                                           TransferFile& file);
  TableReader(const TableFileOptions& options, TransferFile& file);
  virtual ~TableReader() = default;

  /// Read the next row. The names of the columns are not a row.
  /// @param values  Gets the values. An absent value has no text.
  /// @return False at the end, or after an error.
  bool next(SqlRow& values);
  /// Return the names of the columns from the file, or an empty list. They
  /// are there after the first call of next().
  const std::vector<std::string>& names() const { return names_; }
  /// Return the cause of an error, or an empty text.
  const std::string& error() const { return error_; }

 protected:
  /// Read a row, which can also be the one with the names.
  virtual bool read_row(SqlRow& values) = 0;
  /// Return the next byte of the text in UTF-8 without a change of the
  /// position, or -1 at the end.
  int peek();
  /// Return the next byte, or -1 at the end.
  int take();
  /// Read a line without its end.
  /// @return False at the end of the file.
  bool take_line(std::string& line);

  TableFileOptions options_;
  std::string error_;

 private:
  bool fill();

  TransferFile& file_;
  const PcCodePage& page_;
  std::string text_;
  std::size_t at_ = 0;
  bool started_ = false;
  std::vector<std::string> names_;
};

/// Change a value from a file to the form of SQL: a decimal point and no
/// spaces around a number or a date. An empty number is NULL.
/// @param value    The value.
/// @param column   The column of the table.
/// @param decimal  The decimal point of the file.
void to_sql_value(SqlValue& value, const SqlColumn& column, char decimal);

/// Finds the types of columns from the values of a file.
class ColumnFinder {
 public:
  /// @param decimal  The decimal point of the file.
  explicit ColumnFinder(char decimal) : decimal_(decimal) {}
  /// Examine a row.
  void add(const SqlRow& values);
  /// Return the columns for a new table.
  /// @param names  The names from the file, or an empty list.
  std::vector<SqlColumn> columns(const std::vector<std::string>& names) const;

 private:
  /// What the values of a column can be.
  struct Found {
    bool integer = true;
    bool number = true;
    bool date = true;
    bool time = true;
    bool timestamp = true;
    bool any = false;
    bool empty = false;
    int whole = 1;  ///< The largest number of digits before the decimal point.
    int part = 0;   ///< The largest number of digits after it.
    int length = 0;
  };
  char decimal_;
  std::vector<Found> found_;
};

}  // namespace openpcomm
