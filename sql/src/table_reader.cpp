// SPDX-License-Identifier: AGPL-3.0-only
#include <algorithm>
#include <charconv>
#include <set>

#include "openpcomm/table_file.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr std::size_t kPart = 32768;
constexpr std::string_view kMark = "\xef\xbb\xbf";  ///< Tells that a file is UTF-8.
constexpr int kLongestValue = 32739;  ///< The longest VARCHAR that Db2 permits in a table.

const PcCodePage& find_page(int number) {
  const auto* page = PcCodePage::find(number);
  return page != nullptr ? *page : *PcCodePage::find(PcCodePage::kUtf8);
}

/// Remove the spaces around a text.
std::string_view trim(std::string_view text) {
  const auto start = std::min(text.find_first_not_of(' '), text.size());
  text.remove_prefix(start);
  return text.substr(0, text.find_last_not_of(' ') + 1);
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

/// Return true if a text has the same form as an example. A zero in the
/// example is a digit, and an x is a hyphen, a point, a colon or a space.
bool has_form(std::string_view text, std::string_view form) {
  return text.size() == form.size() && std::ranges::equal(text, form, [](char c, char f) {
           return f == '0' ? is_digit(c) : f == 'x' ? std::string_view("-.: T").find(c) != std::string_view::npos : c == f;
         });
}

/// Reads text with a separator between the columns.
class SeparatedReader final : public TableReader {
 public:
  SeparatedReader(const TableFileOptions& options, TransferFile& file)
      : TableReader(options, file), separator_(options.format == TableFormat::Tab ? '\t' : options.separator) {}

 protected:
  bool read_row(SqlRow& values) override {
    values.clear();
    // An empty line is not a row.
    while (peek() == '\r' || peek() == '\n') {
      take();
    }
    if (peek() < 0) {
      return false;
    }
    for (;;) {
      values.push_back(read_value());
      const int c = take();
      if (c == '\r' && peek() == '\n') {
        take();
      }
      if (c != static_cast<unsigned char>(separator_)) {
        return true;
      }
    }
  }

 private:
  /// Read a value until the separator or the end of the line.
  SqlValue read_value() {
    std::string out;
    const bool quoted = peek() == '"';
    if (quoted) {
      take();
      for (int c = take(); c >= 0; c = take()) {
        if (c == '"') {
          if (peek() != '"') {
            break;
          }
          take();
        }
        out += static_cast<char>(c);
      }
    }
    for (int c = peek(); c >= 0 && c != '\r' && c != '\n' && c != static_cast<unsigned char>(separator_); c = peek()) {
      out += static_cast<char>(take());
    }
    return out.empty() && !quoted ? SqlValue() : SqlValue(std::move(out));
  }

  char separator_;
};

/// Reads text in which each column has its width.
class FixedReader final : public TableReader {
 public:
  FixedReader(const TableFileOptions& options, const std::vector<SqlColumn>& columns, TransferFile& file)
      : TableReader(options, file), columns_(columns) {}

 protected:
  bool read_row(SqlRow& values) override {
    std::string line;
    if (!take_line(line)) {
      return false;
    }
    values.clear();
    std::string_view left = line;
    for (const auto& column : columns_) {
      std::string value;
      for (int i = 0; i < column.width() && !left.empty(); ++i) {
        append_utf8(value, take_utf8(left));
      }
      value.erase(value.find_last_not_of(' ') + 1);
      values.emplace_back(std::move(value));
    }
    return true;
  }

 private:
  std::vector<SqlColumn> columns_;
};

/// Reads Data Interchange Format.
class DifReader final : public TableReader {
 public:
  using TableReader::TableReader;

 protected:
  bool read_row(SqlRow& values) override {
    if (!started_) {
      started_ = true;
      // The header has groups of three lines. The last one is DATA.
      for (std::string topic; topic != "DATA";) {
        std::string line;
        if (!take_line(topic) || !take_line(line) || !take_line(line)) {
          error_ = "The file is not a DIF file.";
          return false;
        }
      }
    }
    values.clear();
    bool in_row = false;
    std::string numbers;
    std::string text;
    // A line with a value always starts with 0 or 1. Thus a hyphen is the
    // start of the next row, or the end of the data.
    while (!(in_row && peek() == '-')) {
      if (!take_line(numbers) || !take_line(text)) {
        return in_row;
      }
      if (numbers.starts_with("-1")) {
        if (text.starts_with("EOD")) {
          return in_row;
        }
        in_row = true;
      } else if (numbers.starts_with("0,")) {
        // A number has the text V. Other texts are special values.
        values.push_back(text.starts_with("V") ? SqlValue(numbers.substr(2)) : SqlValue());
      } else {
        values.push_back(unquote(text));
      }
    }
    return true;
  }

 private:
  static SqlValue unquote(std::string_view text) {
    if (text.size() < 2 || text.front() != '"') {
      return text.empty() ? SqlValue() : SqlValue(text);
    }
    std::string out;
    text = text.substr(1, text.size() - 2);
    for (std::size_t i = 0; i < text.size(); ++i) {
      out += text[i];
      if (text[i] == '"' && i + 1 < text.size() && text[i + 1] == '"') {
        ++i;
      }
    }
    return out.empty() ? SqlValue() : SqlValue(std::move(out));
  }

  bool started_ = false;
};

}  // namespace

TableReader::TableReader(const TableFileOptions& options, TransferFile& file)
    : options_(options), file_(file), page_(find_page(options.code_page)) {}

std::unique_ptr<TableReader> TableReader::make(const TableFileOptions& options, const std::vector<SqlColumn>& columns,
                                               TransferFile& file) {
  switch (options.format) {
    case TableFormat::Fixed: return std::make_unique<FixedReader>(options, columns, file);
    case TableFormat::Dif: return std::make_unique<DifReader>(options, file);
    case TableFormat::Xlsx: return nullptr;
    default: return std::make_unique<SeparatedReader>(options, file);
  }
}

bool TableReader::next(SqlRow& values) {
  if (!started_) {
    started_ = true;
    fill();
    if (text_.starts_with(kMark)) {
      at_ = kMark.size();
    }
    if (options_.header) {
      SqlRow first;
      if (!read_row(first)) {
        return false;
      }
      for (const auto& name : first) {
        names_.emplace_back(trim(name.value_or("")));
      }
    }
  }
  return error_.empty() && read_row(values) && error_.empty();
}

/// Read the next part of the file.
/// @return False at the end.
bool TableReader::fill() {
  text_.clear();
  at_ = 0;
  // The start must have all bytes of the mark for UTF-8.
  while (text_.size() < kMark.size()) {
    const auto data = file_.read(kPart);
    if (!data) {
      error_ = "The program could not read the file.";
      return false;
    }
    if (data->empty()) {
      break;
    }
    if (page_.number() == PcCodePage::kUtf8) {
      text_.append(data->begin(), data->end());
      continue;
    }
    for (const auto byte : *data) {
      append_utf8(text_, page_.to_unicode(byte));
    }
  }
  return !text_.empty();
}

int TableReader::peek() {
  if (at_ == text_.size() && !fill()) {
    return -1;
  }
  return static_cast<unsigned char>(text_[at_]);
}

int TableReader::take() {
  const int out = peek();
  at_ += out >= 0 ? 1 : 0;
  return out;
}

bool TableReader::take_line(std::string& line) {
  line.clear();
  if (peek() < 0) {
    return false;
  }
  for (int c = take(); c >= 0 && c != '\n'; c = take()) {
    line += static_cast<char>(c);
  }
  if (line.ends_with('\r')) {
    line.pop_back();
  }
  return true;
}

void to_sql_value(SqlValue& value, const SqlColumn& column, char decimal) {
  if (!value) {
    if (!column.nullable && !column.numeric()) {
      value.emplace();
    }
    return;
  }
  if (column.kind == SqlKind::Text || column.kind == SqlKind::Other) {
    return;
  }
  std::string text(trim(*value));
  if (text.empty()) {
    value.reset();
    return;
  }
  if (column.numeric()) {
    if (decimal != '.') {
      // The point is then the character between groups of digits.
      std::erase(text, '.');
      std::ranges::replace(text, decimal, '.');
    }
    if (column.kind == SqlKind::Integer) {
      // 12.00 is also a correct integer.
      const auto point = text.find('.');
      if (point != std::string::npos && text.find_first_not_of('0', point + 1) == std::string::npos) {
        text.resize(point);
      }
    }
  }
  value = std::move(text);
}

void ColumnFinder::add(const SqlRow& values) {
  found_.resize(std::max(found_.size(), values.size()));
  for (std::size_t i = 0; i < found_.size(); ++i) {
    Found& column = found_[i];
    const std::string_view text = i < values.size() && values[i] ? trim(*values[i]) : std::string_view();
    if (text.empty()) {
      column.empty = true;
      continue;
    }
    column.any = true;
    column.length = std::max(column.length, static_cast<int>(values[i]->size()));
    column.date = column.date && has_form(text, "0000-00-00");
    column.time = column.time && (has_form(text, "00:00:00") || has_form(text, "00.00.00"));
    column.timestamp = column.timestamp && text.size() >= 19 && has_form(text.substr(0, 19), "0000-00-00x00x00x00");

    std::string_view digits = text;
    if (digits.starts_with('-') || digits.starts_with('+')) {
      digits.remove_prefix(1);
    }
    const auto point = std::min(digits.find(decimal_), digits.size());
    const auto whole = digits.substr(0, point);
    const auto part = digits.substr(std::min(point + 1, digits.size()));
    // A number with a zero at its start is possibly a code, not a number.
    const bool code = whole.size() > 1 && whole.front() == '0';
    column.number = column.number && !code && whole.size() + part.size() > 0 && std::ranges::all_of(whole, is_digit) &&
                    std::ranges::all_of(part, is_digit);
    column.integer = column.integer && column.number && point == digits.size();
    column.whole = std::max(column.whole, static_cast<int>(whole.size()));
    column.part = std::max(column.part, static_cast<int>(part.size()));
  }
}

std::vector<SqlColumn> ColumnFinder::columns(const std::vector<std::string>& names) const {
  constexpr int kMostDigits = 31;
  std::vector<SqlColumn> out;
  std::set<std::string> used;
  for (std::size_t i = 0; i < found_.size(); ++i) {
    const Found& found = found_[i];
    SqlColumn column;
    // A name has only letters, digits and the underscore.
    for (char c : i < names.size() ? names[i] : std::string()) {
      c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 0x20) : c;
      column.name += (c >= 'A' && c <= 'Z') || is_digit(c) ? c : '_';
    }
    if (column.name.empty() || is_digit(column.name[0]) || column.name[0] == '_') {
      column.name.insert(0, "C" + std::to_string(i + 1));
    }
    while (!used.insert(column.name).second) {
      column.name += "_" + std::to_string(i + 1);
    }
    column.nullable = true;
    if (!found.any) {
      column.length = 1;
    } else if (found.integer && found.whole <= 18) {
      column.kind = SqlKind::Integer;
      column.length = found.whole <= 9 ? 4 : 8;
    } else if (found.number && found.whole + found.part <= kMostDigits) {
      column.kind = SqlKind::Decimal;
      column.precision = found.whole + found.part;
      column.scale = found.part;
    } else if (found.date) {
      column.kind = SqlKind::Date;
    } else if (found.time) {
      column.kind = SqlKind::Time;
    } else if (found.timestamp) {
      column.kind = SqlKind::Timestamp;
      column.length = 26;
    } else {
      column.length = std::min(found.length, kLongestValue);
    }
    out.push_back(std::move(column));
  }
  return out;
}

}  // namespace openpcomm
