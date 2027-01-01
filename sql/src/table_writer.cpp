// SPDX-License-Identifier: AGPL-3.0-only
#include <algorithm>
#include <array>

#include "openpcomm/table_file.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr std::size_t kBuffer = 32768;
constexpr const char* kLineEnd = "\r\n";

const PcCodePage& find_page(int number) {
  const auto* page = PcCodePage::find(number);
  return page != nullptr ? *page : *PcCodePage::find(PcCodePage::kUtf8);
}

/// Return the number of characters of UTF-8 text.
std::size_t count_characters(std::string_view text) {
  return static_cast<std::size_t>(std::ranges::count_if(text, [](char c) { return (c & 0xc0) != 0x80; }));
}

/// Writes text with a separator between the columns.
class SeparatedWriter final : public TableWriter {
 public:
  SeparatedWriter(const TableFileOptions& options, TransferFile& file)
      : TableWriter(options, file), separator_(options.format == TableFormat::Tab ? '\t' : options.separator) {}

 protected:
  void write_start() override {
    // The mark tells Excel that the text is UTF-8.
    if (options_.code_page == PcCodePage::kUtf8) {
      put("\xef\xbb\xbf");
    }
    if (options_.header) {
      write_line(names(), true);
    }
  }
  void write_row(const SqlRow& values) override { write_line(values, false); }

 private:
  void write_line(const SqlRow& values, bool header) {
    line_.clear();
    for (std::size_t i = 0; i < values.size(); ++i) {
      if (i != 0) {
        line_ += separator_;
      }
      if (!values[i]) {
        continue;  // NULL is an empty field. Empty text has quotation marks.
      }
      add(header ? *values[i] : local_value(columns_[i], *values[i]));
    }
    put(line_ += kLineEnd);
  }

  /// Add a value, with quotation marks if it has a special character.
  void add(const std::string& value) {
    const bool plain = !value.empty() && value.front() != ' ' && value.back() != ' ' &&
                       std::ranges::none_of(value, [this](char c) { return c == separator_ || c == '"' || c == '\r' || c == '\n'; });
    if (plain) {
      line_ += value;
      return;
    }
    line_ += '"';
    for (const char c : value) {
      line_ += c;
      if (c == '"') {
        line_ += c;
      }
    }
    line_ += '"';
  }

  char separator_;
  std::string line_;
};

/// Writes text in which each column has its width.
class FixedWriter final : public TableWriter {
 public:
  using TableWriter::TableWriter;

 protected:
  void write_start() override {
    if (options_.header) {
      write_line(names(), true);
    }
  }
  void write_row(const SqlRow& values) override { write_line(values, false); }

 private:
  void write_line(const SqlRow& values, bool header) {
    std::string line;
    for (std::size_t i = 0; i < values.size(); ++i) {
      const SqlColumn& column = columns_[i];
      const auto width = static_cast<std::size_t>(column.width());
      std::string value = values[i] ? (header ? *values[i] : local_value(column, *values[i])) : std::string();
      while (count_characters(value) > width) {
        // Remove the last character with all of its bytes.
        while ((value.back() & 0xc0) == 0x80) {
          value.pop_back();
        }
        value.pop_back();
      }
      // A line end in a value is not possible in this format.
      std::ranges::replace_if(value, [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
      const std::string space(width - count_characters(value), ' ');
      line += column.numeric() ? space + value : value + space;
    }
    put(line + kLineEnd);
  }
};

/// Writes a file that must have data about all rows at its start. This class
/// keeps the rows until the end.
class CollectingWriter : public TableWriter {
 public:
  using TableWriter::TableWriter;

 protected:
  std::string rows_;
  std::size_t count_ = 0;
};

/// Writes Data Interchange Format.
class DifWriter final : public CollectingWriter {
 public:
  using CollectingWriter::CollectingWriter;

 protected:
  void write_start() override {
    if (options_.header) {
      add(names(), true);
    }
  }
  void write_row(const SqlRow& values) override { add(values, false); }
  void write_end() override {
    put("TABLE\r\n0,1\r\n\"OpenPCOMM\"\r\n");
    put("VECTORS\r\n0," + std::to_string(columns_.size()) + "\r\n\"\"\r\n");
    put("TUPLES\r\n0," + std::to_string(count_) + "\r\n\"\"\r\n");
    put("DATA\r\n0,0\r\n\"\"\r\n");
    put(rows_);
    put("-1,0\r\nEOD\r\n");
  }

 private:
  void add(const SqlRow& values, bool header) {
    ++count_;
    rows_ += "-1,0\r\nBOT\r\n";
    for (std::size_t i = 0; i < values.size(); ++i) {
      if (values[i] && !header && columns_[i].numeric()) {
        rows_ += "0," + *values[i] + "\r\nV\r\n";
        continue;
      }
      rows_ += "1,0\r\n\"";
      for (const char c : values[i].value_or("")) {
        rows_ += c == '\r' || c == '\n' ? ' ' : c;
        if (c == '"') {
          rows_ += c;
        }
      }
      rows_ += "\"\r\n";
    }
  }
};

/// Return the checksum of ZIP files.
std::uint32_t crc32(std::string_view data) {
  static const auto table = [] {
    std::array<std::uint32_t, 256> out{};
    for (std::uint32_t i = 0; i < out.size(); ++i) {
      std::uint32_t value = i;
      for (int bit = 0; bit < 8; ++bit) {
        value = (value & 1) != 0 ? value >> 1 ^ 0xedb88320 : value >> 1;
      }
      out[i] = value;
    }
    return out;
  }();
  std::uint32_t crc = 0xffffffff;
  for (const char c : data) {
    crc = crc >> 8 ^ table[(crc ^ static_cast<std::uint8_t>(c)) & 0xff];
  }
  return ~crc;
}

/// Return the number of days from 1970-01-01 to a date of the Gregorian
/// calendar.
int days_from_civil(int year, int month, int day) {
  year -= month <= 2 ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const int year_of_era = year - era * 400;
  const int day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year - 719468;
}

/// Writes Office Open XML for Excel. The ZIP file has no compression.
class XlsxWriter final : public CollectingWriter {
 public:
  using CollectingWriter::CollectingWriter;

 protected:
  void write_start() override {
    if (options_.header) {
      open_row();
      for (const auto& name : names()) {
        add_text(*name, 1);
      }
      rows_ += "</row>";
    }
  }

  void write_row(const SqlRow& values) override {
    if (count_ == kMostRows) {
      error_ = "An Excel file can have only 1,048,576 rows. Use a different file type, or select less data.";
      return;
    }
    open_row();
    for (std::size_t i = 0; i < values.size(); ++i) {
      add_value(columns_[i], values[i]);
    }
    rows_ += "</row>";
  }

  void write_end() override {
    constexpr const char* kXml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
    const std::string types = "application/vnd.openxmlformats-officedocument.spreadsheetml.";
    const std::string relations = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
    const std::string main = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
    const std::string package = "http://schemas.openxmlformats.org/package/2006/";
    add_file("[Content_Types].xml",
             std::string(kXml) + "<Types xmlns=\"" + package + "content-types\">"
             "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
             "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
             "<Override PartName=\"/xl/workbook.xml\" ContentType=\"" + types + "sheet.main+xml\"/>"
             "<Override PartName=\"/xl/styles.xml\" ContentType=\"" + types + "styles+xml\"/>"
             "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"" + types + "worksheet+xml\"/></Types>");
    add_file("_rels/.rels",
             std::string(kXml) + "<Relationships xmlns=\"" + package + "relationships\"><Relationship Id=\"rId1\" Type=\"" +
             relations + "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
    add_file("xl/workbook.xml",
             std::string(kXml) + "<workbook xmlns=\"" + main + "\" xmlns:r=\"" + relations +
             "\"><sheets><sheet name=\"Data\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>");
    add_file("xl/_rels/workbook.xml.rels",
             std::string(kXml) + "<Relationships xmlns=\"" + package + "relationships\">"
             "<Relationship Id=\"rId1\" Type=\"" + relations + "/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
             "<Relationship Id=\"rId2\" Type=\"" + relations + "/styles\" Target=\"styles.xml\"/></Relationships>");
    // The styles are: usual, the names, a date, a time, and a timestamp.
    add_file("xl/styles.xml",
             std::string(kXml) + "<styleSheet xmlns=\"" + main + "\"><numFmts count=\"2\">"
             "<numFmt numFmtId=\"164\" formatCode=\"yyyy\\-mm\\-dd\"/>"
             "<numFmt numFmtId=\"165\" formatCode=\"yyyy\\-mm\\-dd\\ hh:mm:ss\"/></numFmts>"
             "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font>"
             "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
             "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
             "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
             "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
             "<cellXfs count=\"5\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
             "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>"
             "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
             "<xf numFmtId=\"21\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
             "<xf numFmtId=\"165\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
             "</cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>");
    std::string sheet = std::string(kXml) + "<worksheet xmlns=\"" + main + "\"><cols>";
    for (std::size_t i = 0; i < columns_.size(); ++i) {
      const std::string number = std::to_string(i + 1);
      const int name = static_cast<int>(columns_[i].name.size());
      const int width = std::min(std::max(columns_[i].width(), name) + 2, 60);
      sheet += "<col min=\"" + number + "\" max=\"" + number + "\" width=\"" + std::to_string(width) + "\" customWidth=\"1\"/>";
    }
    sheet += "</cols><sheetData>";
    rows_.insert(0, sheet);
    rows_ += "</sheetData></worksheet>";
    add_file("xl/worksheets/sheet1.xml", rows_);
    write_directory();
  }

 private:
  static constexpr std::size_t kMostRows = 1048576;
  static constexpr int kMostDigits = 15;  ///< Excel keeps only these digits of a number.
  static constexpr int kDateStyle = 2;
  static constexpr int kTimeStyle = 3;
  static constexpr int kTimestampStyle = 4;

  void open_row() {
    ++count_;
    rows_ += "<row>";
  }

  /// Add a cell with text.
  void add_text(std::string_view text, int style) {
    rows_ += style == 0 ? "<c t=\"inlineStr\"" : "<c s=\"" + std::to_string(style) + "\" t=\"inlineStr\"";
    rows_ += "><is><t xml:space=\"preserve\">";
    for (const char c : text) {
      switch (c) {
        case '&': rows_ += "&amp;"; break;
        case '<': rows_ += "&lt;"; break;
        case '>': rows_ += "&gt;"; break;
        default:
          // XML does not permit most control characters.
          rows_ += static_cast<unsigned char>(c) < 0x20 && c != '\t' && c != '\n' && c != '\r' ? ' ' : c;
          break;
      }
    }
    rows_ += "</t></is></c>";
  }

  void add_number(std::string_view number, int style) {
    rows_ += style == 0 ? "<c><v>" : "<c s=\"" + std::to_string(style) + "\"><v>";
    rows_.append(number) += "</v></c>";
  }

  void add_value(const SqlColumn& column, const SqlValue& value) {
    if (!value) {
      rows_ += "<c/>";
      return;
    }
    const auto digits = std::ranges::count_if(*value, [](char c) { return c >= '0' && c <= '9'; });
    if (column.kind == SqlKind::Float ? value->find_first_of("in") == std::string::npos
                                      : column.numeric() && digits <= kMostDigits) {
      add_number(*value, 0);
      return;
    }
    if (const auto serial = to_serial(column.kind, *value); !serial.empty()) {
      add_number(serial, column.kind == SqlKind::Date ? kDateStyle : column.kind == SqlKind::Time ? kTimeStyle : kTimestampStyle);
      return;
    }
    add_text(*value, 0);
  }

  /// Change a date or a time of SQL to the number of Excel, which counts the
  /// days from 1899-12-30.
  /// @return An empty text if Excel does not have the date.
  static std::string to_serial(SqlKind kind, std::string_view text) {
    const auto number = [&text](std::size_t at, std::size_t size) {
      int out = 0;
      for (std::size_t i = at; i < at + size; ++i) {
        const char c = i < text.size() ? text[i] : 'x';
        if (c < '0' || c > '9') {
          return -1;
        }
        out = out * 10 + c - '0';
      }
      return out;
    };
    int day = 0;
    std::size_t clock = 0;
    if (kind == SqlKind::Date || kind == SqlKind::Timestamp) {
      const int year = number(0, 4);
      const int month = number(5, 2);
      const int date = number(8, 2);
      // Excel has an error in the days before March 1900.
      if (year < 1901 || month < 1 || date < 1) {
        return {};
      }
      day = days_from_civil(year, month, date) + 25569;
      clock = 11;
      if (kind == SqlKind::Date) {
        return std::to_string(day);
      }
    } else if (kind != SqlKind::Time) {
      return {};
    }
    const int hour = number(clock, 2);
    const int minute = number(clock + 3, 2);
    const int second = number(clock + 6, 2);
    if (hour < 0 || minute < 0 || second < 0) {
      return {};
    }
    constexpr std::int64_t kDay = 86400;
    constexpr std::int64_t kUnit = 100000000000;  // The number has 11 digits after its point.
    const std::int64_t part = ((hour * 3600LL + minute * 60 + second) * kUnit + kDay / 2) / kDay;
    std::string digits = std::to_string(part % kUnit);
    digits.insert(0, 11 - digits.size(), '0');
    return std::to_string(day + part / kUnit) + "." + digits;
  }

  static void add16(std::string& out, std::size_t value) {
    out += static_cast<char>(value);
    out += static_cast<char>(value >> 8);
  }
  static void add32(std::string& out, std::size_t value) {
    add16(out, value);
    add16(out, value >> 16);
  }

  /// Add a file to the ZIP file.
  void add_file(const std::string& name, const std::string& data) {
    std::string common;
    add16(common, 20);      // The version of the format.
    add16(common, 0x0800);  // The name is UTF-8.
    add16(common, 0);       // No compression.
    add32(common, 0x00210000);  // The date 1980-01-01.
    add32(common, crc32(data));
    add32(common, data.size());
    add32(common, data.size());
    add16(common, name.size());
    add16(common, 0);
    directory_ += std::string("PK\x01\x02\x14\x00", 6) + common;
    add16(directory_, 0);
    add16(directory_, 0);
    add16(directory_, 0);
    add32(directory_, 0);
    add32(directory_, offset_);
    directory_ += name;
    ++files_;
    put_raw(std::string("PK\x03\x04", 4) + common + name);
    put_raw(data);
  }

  void write_directory() {
    const std::size_t start = offset_;
    const std::size_t size = directory_.size();
    put_raw(directory_);
    std::string end("PK\x05\x06\0\0\0\0", 8);
    add16(end, files_);
    add16(end, files_);
    add32(end, size);
    add32(end, start);
    add16(end, 0);
    put_raw(end);
  }

  void put_raw(std::string_view data) {
    offset_ += data.size();
    put_bytes({reinterpret_cast<const std::uint8_t*>(data.data()), data.size()});
  }

  std::string directory_;
  std::size_t offset_ = 0;
  std::size_t files_ = 0;
};

}  // namespace

TableWriter::TableWriter(const TableFileOptions& options, TransferFile& file)
    : options_(options), file_(file), page_(find_page(options.code_page)) {}

std::unique_ptr<TableWriter> TableWriter::make(const TableFileOptions& options, TransferFile& file) {
  switch (options.format) {
    case TableFormat::Fixed: return std::make_unique<FixedWriter>(options, file);
    case TableFormat::Dif: return std::make_unique<DifWriter>(options, file);
    case TableFormat::Xlsx: return std::make_unique<XlsxWriter>(options, file);
    default: return std::make_unique<SeparatedWriter>(options, file);
  }
}

void TableWriter::begin(const std::vector<SqlColumn>& columns) {
  columns_ = columns;
  write_start();
}

void TableWriter::row(const SqlRow& values) {
  if (error_.empty()) {
    write_row(values);
  }
}

bool TableWriter::end() {
  if (error_.empty()) {
    write_end();
    flush();
  }
  return error_.empty();
}

void TableWriter::put(std::string_view text) {
  if (page_.number() == PcCodePage::kUtf8) {
    put_bytes({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    return;
  }
  while (!text.empty()) {
    page_.append(buffer_, take_utf8(text));
  }
  put_bytes({});
}

void TableWriter::put_bytes(ByteView data) {
  append(buffer_, data);
  if (buffer_.size() >= kBuffer) {
    flush();
  }
}

void TableWriter::flush() {
  if (error_.empty() && !buffer_.empty() && !file_.write(buffer_)) {
    error_ = "The program could not write the file. Possibly the disk is full.";
  }
  buffer_.clear();
}

SqlRow TableWriter::names() const {
  SqlRow out;
  for (const auto& column : columns_) {
    out.emplace_back(column.name);
  }
  return out;
}

std::string TableWriter::local_value(const SqlColumn& column, const std::string& value) const {
  std::string out = value;
  if (options_.decimal != '.' && column.numeric()) {
    std::ranges::replace(out, '.', options_.decimal);
  }
  return out;
}

}  // namespace openpcomm
