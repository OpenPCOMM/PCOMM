// SPDX-License-Identifier: AGPL-3.0-only
// The formats of the data in DRDA messages. Refer to "DRDA, Version 4,
// Volume 1" of The Open Group, chapter 5.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/sql_types.h"

namespace openpcomm {

/// How a server writes numbers and text.
struct DrdaEnvironment {
  bool little_endian = false;
  int single_ccsid = 500;    ///< For text with one byte for each character.
  int double_ccsid = 13488;  ///< For text with two bytes for each character.
  int mixed_ccsid = 500;     ///< For text with characters of different lengths.

  /// Use the parameter TYPDEFNAM.
  /// @return False if the program does not know the environment.
  bool set_name(std::string_view name);
  /// Use the parameter TYPDEFOVR.
  void set_overrides(ByteView data);
};

/// Changes text of one CCSID to UTF-8.
class CcsidDecoder {
 public:
  /// The CCSID of bytes that are not text.
  static constexpr int kBinary = 65535;

  /// @param ccsid  The coded character set identifier.
  explicit CcsidDecoder(int ccsid = kBinary);
  /// Return true if the program knows the CCSID.
  bool valid() const { return form_ != Form::Unknown; }
  /// Add text to UTF-8 text. Bytes that are not text become digits.
  void append(std::string& out, ByteView data) const;

 private:
  enum class Form : std::uint8_t { Unknown, Binary, Utf8, Utf16, Table };
  Form form_ = Form::Unknown;
  std::array<char32_t, 256> table_{};
};

/// Reads the fields of an object one after the other. After an error, each
/// function gives zero or an empty text.
class DrdaCursor {
 public:
  /// @param data         The bytes. They must stay there.
  /// @param environment  How the server writes them. It must stay there.
  DrdaCursor(ByteView data, const DrdaEnvironment& environment) : data_(data), environment_(environment) {}

  bool failed() const { return failed_; }
  std::size_t left() const { return data_.size(); }
  /// Take bytes.
  ByteView take(std::size_t size);
  /// Take a number with a sign.
  /// @param size  The number of bytes.
  std::int64_t number(std::size_t size);
  /// Take the byte before a group or a value that can be absent.
  /// @return True if the group is there.
  bool present() { return !left() || static_cast<std::int8_t>(take(1)[0]) >= 0; }
  /// Take a text with its length.
  /// @param ccsid  The CCSID.
  std::string text(int ccsid);
  /// Take the two forms of a name. One of them is empty.
  std::string name();

 private:
  ByteView data_;
  const DrdaEnvironment& environment_;
  bool failed_ = false;
};

/// The result of a statement: the object SQLCARD.
struct SqlResult {
  int code = 0;  ///< A negative number is an error, and 100 is the end of the data.
  std::string state = {};
  std::string tokens = {};  ///< The names and values for the message, with spaces between them.
  int rows = 0;             ///< The number of rows that the statement changed.
  std::string cause = {};   ///< An error that the program found, not the server.

  bool failed() const { return code < 0 || !cause.empty(); }
  /// Return a text for the user.
  std::string message() const;
};

/// Read a result.
SqlResult read_sql_result(DrdaCursor& in);
/// Read the object SQLDARD: a result and the columns of a statement.
/// @param columns  Gets the columns.
SqlResult read_sql_columns(DrdaCursor& in, std::vector<SqlColumn>& columns);

/// Reads the rows of a query.
class DrdaRows {
 public:
  /// Read the object QRYDSC.
  /// @param data         The object.
  /// @param environment  How the server writes the data.
  /// @param binary_ccsid  The CCSID for columns with bytes that are not
  ///                     text, or CcsidDecoder::kBinary for digits.
  /// @return An empty text, or the cause of an error.
  std::string describe(ByteView data, const DrdaEnvironment& environment, int binary_ccsid);
  /// Add an object QRYDTA. A row can continue in the next object.
  void add(ByteView data);
  /// Read the next row.
  /// @param row     Gets the values.
  /// @param result  Gets the state of the row.
  /// @return False if there is no complete row, or after an error.
  bool next(SqlRow& row, SqlResult& result);
  /// Return true if the data does not agree with the description.
  bool failed() const { return failed_; }
  std::size_t columns() const { return fields_.size(); }

 private:
  /// One column of the data.
  struct Field {
    int type = 0;  ///< The type of DRDA without the bit for NULL.
    bool nullable = false;
    int length = 0;
    CcsidDecoder decoder{};
  };
  std::size_t size_of(const Field& field, ByteView data) const;
  void read_value(const Field& field, ByteView data, std::string& out) const;

  DrdaEnvironment environment_;
  std::vector<Field> fields_;
  Bytes data_;
  std::size_t at_ = 0;
  bool failed_ = false;
};

/// Makes the object SQLDTA with the values of one row for a statement with
/// parameters.
class DrdaParameters {
 public:
  /// @param columns  The columns that get the values.
  explicit DrdaParameters(const std::vector<SqlColumn>& columns);
  /// Return the descriptor of the values.
  const Bytes& descriptor() const { return descriptor_; }
  /// Change a row to the format of the object.
  /// @param row    The values. Each column must have one.
  /// @param out    Gets the bytes.
  /// @return The number of the first column with a value that is not
  ///         correct, or -1.
  int write(const SqlRow& row, Bytes& out) const;

 private:
  std::vector<SqlColumn> columns_;
  Bytes descriptor_;
};

/// The name of the format for the data that this program sends: high byte
/// first, numbers of IEEE.
inline constexpr const char* kDrdaFormat = "QTDSQLASC";

}  // namespace openpcomm
