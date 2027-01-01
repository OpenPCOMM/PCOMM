// SPDX-License-Identifier: AGPL-3.0-only
#include "memory_file.h"
#include "openpcomm/table_file.h"
#include "test.h"

using namespace openpcomm;
using test::MemoryFile;

namespace {

const std::vector<SqlColumn> kColumns = {{.name = "ID", .kind = SqlKind::Integer, .length = 4, .nullable = false},
                                         {.name = "AMOUNT", .kind = SqlKind::Decimal, .precision = 7, .scale = 2},
                                         {.name = "NAME", .kind = SqlKind::Text, .length = 8},
                                         {.name = "DAY", .kind = SqlKind::Date}};
const std::vector<SqlRow> kRows = {{"1", "-12.50", "M\xc3\xbcller", "2024-02-29"},
                                   {"2", std::nullopt, "a,\"b\";c", std::nullopt},
                                   {"-3", "0.05", "", "1999-12-31"}};

/// Write the rows of the test.
std::string write(const TableFileOptions& options) {
  MemoryFile file;
  const auto writer = TableWriter::make(options, file);
  writer->begin(kColumns);
  for (const auto& row : kRows) {
    writer->row(row);
  }
  CHECK(writer->end());
  return file.text();
}

/// Read all rows, and change them to SQL values.
std::vector<SqlRow> read(const TableFileOptions& options, const std::string& text, std::size_t part = 100000) {
  MemoryFile file(text, part);
  const auto reader = TableReader::make(options, kColumns, file);
  std::vector<SqlRow> out;
  for (SqlRow row; reader->next(row);) {
    for (std::size_t i = 0; i < row.size() && i < kColumns.size(); ++i) {
      to_sql_value(row[i], kColumns[i], options.decimal);
    }
    out.push_back(row);
  }
  CHECK_EQ(reader->error(), "");
  return out;
}

}  // namespace

TEST(table_csv) {
  CHECK_EQ(write({}),
           "\xef\xbb\xbf"
           "ID,AMOUNT,NAME,DAY\r\n"
           "1,-12.50,M\xc3\xbcller,2024-02-29\r\n"
           "2,,\"a,\"\"b\"\";c\",\r\n"
           "-3,0.05,\"\",1999-12-31\r\n");
  // The form that Excel uses in many countries of Europe.
  CHECK_EQ(write({.header = false, .code_page = 1252, .separator = ';', .decimal = ','}),
           "1;-12,50;M\xfcller;2024-02-29\r\n"
           "2;;\"a,\"\"b\"\";c\";\r\n"
           "-3;0,05;\"\";1999-12-31\r\n");
}

TEST(table_files_in_both_directions) {
  for (const auto format : {TableFormat::Csv, TableFormat::Tab, TableFormat::Dif}) {
    for (const bool header : {true, false}) {
      for (const int page : {65001, 1252}) {
        const TableFileOptions options{.format = format, .header = header, .code_page = page};
        for (const std::size_t part : {1U, 7U, 100000U}) {
          auto rows = read(options, write(options), part);
          if (format == TableFormat::Dif) {
            // DIF has no difference between NULL and empty text.
            rows.at(2).at(2) = "";
          }
          CHECK(rows == kRows);
        }
      }
    }
  }
}

TEST(table_fixed_text) {
  const TableFileOptions options{.format = TableFormat::Fixed};
  const std::string text = write(options);
  CHECK_EQ(text,
           "         ID   AMOUNTNAME    DAY       \r\n"
           "          1   -12.50M\xc3\xbcller  2024-02-29\r\n"
           "          2         a,\"b\";c           \r\n"
           "         -3     0.05        1999-12-31\r\n");
  CHECK(read(options, text) == kRows);
}

TEST(table_xlsx) {
  // The file is a ZIP file without compression, thus the text is visible.
  const std::string data = write({.format = TableFormat::Xlsx});
  CHECK(data.starts_with("PK\x03\x04"));
  CHECK(data.find("<row><c><v>1</v></c><c><v>-12.50</v></c><c t=\"inlineStr\"><is><t xml:space=\"preserve\">M\xc3\xbcller</t></is></c>"
                  "<c s=\"2\"><v>45351</v></c></row>") != std::string::npos);
  CHECK(data.find("[Content_Types].xml") != std::string::npos);
  MemoryFile file;
  CHECK(TableReader::make({.format = TableFormat::Xlsx}, {}, file) == nullptr);
}

TEST(table_csv_of_other_programs) {
  // Line ends of Unix, empty lines, a line end in a value, and a last line
  // without an end.
  const auto rows = read({.header = false}, "1,2,\"a\nb\"\n\n 4 , 5.00 ,x y,\n6,7,z");
  CHECK_EQ(rows.size(), 3U);
  CHECK(rows.at(0) == (SqlRow{"1", "2", "a\nb"}));
  CHECK(rows.at(1) == (SqlRow{"4", "5.00", "x y", std::nullopt}));
  CHECK(rows.at(2) == (SqlRow{"6", "7", "z"}));
}

TEST(table_values_for_sql) {
  const auto change = [](SqlValue value, const SqlColumn& column, char decimal) {
    to_sql_value(value, column, decimal);
    return value.value_or("NULL");
  };
  CHECK_EQ(change("1.234,50", kColumns[1], ','), "1234.50");
  CHECK_EQ(change("12.00", kColumns[0], '.'), "12");
  CHECK_EQ(change("12.01", kColumns[0], '.'), "12.01");
  CHECK_EQ(change("  ", kColumns[1], '.'), "NULL");
  CHECK_EQ(change(" a ", kColumns[2], '.'), " a ");
  CHECK_EQ(change(std::nullopt, {.name = "T", .nullable = false}, '.'), "");
}

TEST(table_types_from_a_file) {
  ColumnFinder finder('.');
  finder.add({"1", "1.5", "007", "2024-02-29", "12:34:56", "2024-02-29 12:34:56", "x", std::nullopt, "12345678901"});
  finder.add({"-20", "123", "1", "2024-03-01", "00:00:00", "2024-02-29-12.34.56.123", "M\xc3\xbc", "", "1"});
  const auto columns = finder.columns({"id", "Unit price", "id", "", "5th"});
  const char* names[] = {"ID", "UNIT_PRICE", "ID_3", "C4", "C55TH", "C6", "C7", "C8", "C9"};
  const char* types[] = {"INTEGER", "DECIMAL(4, 1)", "VARCHAR(3)", "DATE", "TIME", "TIMESTAMP", "VARCHAR(3)", "VARCHAR(1)", "BIGINT"};
  CHECK_EQ(columns.size(), std::size(names));
  for (std::size_t i = 0; i < columns.size(); ++i) {
    CHECK_EQ(columns[i].name, names[i]);
    CHECK_EQ(sql_type(columns[i]), types[i]);
  }
}
