// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/data_request.h"

#include <algorithm>
#include <charconv>
#include <iterator>

namespace openpcomm {

namespace {

constexpr const char* kSection = "DataTransfer";
constexpr const char* kFormats[] = {"csv", "tab", "fixed", "dif", "xlsx"};
constexpr const char* kActions[] = {"add", "replace", "create"};
/// The name of a member for the statements. QTEMP belongs to the connection.
constexpr const char* kAlias = "QTEMP.OPENPCOMM";

/// The texts of a request and their keys.
constexpr std::pair<const char*, std::string DataRequest::*> kTexts[] = {
    {"Host", &DataRequest::host},
    {"TrustedCertificate", &DataRequest::trusted_certificate},
    {"Database", &DataRequest::database},
    {"User", &DataRequest::user},
    {"PackageLibrary", &DataRequest::collection},
    {"Table", &DataRequest::table},
    {"Columns", &DataRequest::columns},
    {"Where", &DataRequest::where},
    {"Order", &DataRequest::order},
    {"Statement", &DataRequest::sql},
    {"File", &DataRequest::file}};

/// Read a number in a range.
void read_number(const IniFile& ini, const char* key, int& value, int least, int most) {
  const std::string text = ini.get(kSection, key, "");
  int number = 0;
  const auto end = std::from_chars(text.data(), text.data() + text.size(), number);
  if (!text.empty() && end.ec == std::errc() && number >= least && number <= most) {
    value = number;
  }
}

/// Read a value that is one of a list of names.
template <typename Value, std::size_t N>
void read_name(const IniFile& ini, const char* key, const char* const (&names)[N], Value& value) {
  const auto found = std::ranges::find(names, ini.get(kSection, key, ""));
  if (found != std::end(names)) {
    value = static_cast<Value>(found - std::begin(names));
  }
}

/// Return a text on one line.
std::string one_line(std::string text) {
  std::ranges::replace_if(text, [](char c) { return c == '\r' || c == '\n' || c == '\t'; }, ' ');
  return text;
}

}  // namespace

std::string sql_name(const std::string& name) {
  const auto usual = [](char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '#' || c == '@' || c == '$';
  };
  if (name.starts_with('"') || (!name.empty() && !(name[0] >= '0' && name[0] <= '9') && name[0] != '_' && std::ranges::all_of(name, usual))) {
    return name;
  }
  std::string out = "\"";
  for (const char c : name) {
    out += c;
    if (c == '"') {
      out += c;
    }
  }
  return out + '"';
}

TableName TableName::parse(const std::string& text) {
  TableName out;
  std::string left = text;
  // A name in quotation marks can contain each character.
  const auto find = [&left](std::string_view characters) {
    bool quoted = false;
    for (std::size_t i = 0; i < left.size(); ++i) {
      quoted = quoted != (left[i] == '"');
      if (!quoted && characters.find(left[i]) != std::string_view::npos) {
        return i;
      }
    }
    return std::string::npos;
  };
  left.erase(0, left.find_first_not_of(' '));
  left.erase(left.find_last_not_of(' ') + 1);
  if (const auto open = find("("); open != std::string::npos && left.ends_with(')')) {
    out.member = left.substr(open + 1, left.size() - open - 2);
    left.resize(open);
  }
  if (const auto point = find("/."); point != std::string::npos) {
    out.library = left.substr(0, point);
    left.erase(0, point + 1);
  }
  out.table = left;
  return out;
}

std::string TableName::sql() const { return (library.empty() ? "" : sql_name(library) + ".") + sql_name(table); }

void DataRequest::read(const IniFile& ini) {
  for (const auto& [key, member] : kTexts) {
    this->*member = ini.get(kSection, key, this->*member);
  }
  secure = ini.get(kSection, "Security", secure ? "yes" : "no") != "no";
  port = secure ? kSecurePort : kPort;
  read_number(ini, "Port", port, 1, 65535);
  read_number(ini, "MostRows", most_rows, 0, 2147483647);
  read_number(ini, "BinaryCcsid", binary_ccsid, 1, 65535);
  read_name(ini, "Action", kActions, action);
  read_name(ini, "FileType", kFormats, format.format);
  format.header = ini.get(kSection, "ColumnNames", format.header ? "yes" : "no") != "no";
  read_number(ini, "FileCodePage", format.code_page, 1, 65535);
  const std::string separator = ini.get(kSection, "Separator", "");
  format.separator = separator.size() == 1 ? separator[0] : format.separator;
  const std::string decimal = ini.get(kSection, "DecimalPoint", "");
  format.decimal = decimal.size() == 1 ? decimal[0] : format.decimal;
}

void DataRequest::write(IniFile& ini) const {
  for (const auto& [key, member] : kTexts) {
    ini.set(kSection, key, one_line(this->*member));
  }
  ini.set(kSection, "Security", secure ? "yes" : "no");
  ini.set(kSection, "Port", std::to_string(port));
  ini.set(kSection, "MostRows", std::to_string(most_rows));
  ini.set(kSection, "BinaryCcsid", std::to_string(binary_ccsid));
  ini.set(kSection, "Action", kActions[static_cast<std::size_t>(action)]);
  ini.set(kSection, "FileType", kFormats[static_cast<std::size_t>(format.format)]);
  ini.set(kSection, "ColumnNames", format.header ? "yes" : "no");
  ini.set(kSection, "FileCodePage", std::to_string(format.code_page));
  ini.set(kSection, "Separator", std::string(1, format.separator));
  ini.set(kSection, "DecimalPoint", std::string(1, format.decimal));
}

std::string DataRequest::alias_statement() const {
  const TableName name = TableName::parse(table);
  if (name.member.empty() || !sql.empty()) {
    return {};
  }
  return std::string("CREATE ALIAS ") + kAlias + " FOR " + name.sql() + "(" + sql_name(name.member) + ")";
}

std::string DataRequest::table_sql() const { return alias_statement().empty() ? TableName::parse(table).sql() : kAlias; }

std::string DataRequest::select() const {
  if (!sql.empty()) {
    return one_line(sql);
  }
  std::string out = "SELECT " + (columns.empty() ? "*" : one_line(columns)) + " FROM " + table_sql();
  if (!where.empty()) {
    out += " WHERE " + one_line(where);
  }
  if (!order.empty()) {
    out += " ORDER BY " + one_line(order);
  }
  if (most_rows > 0) {
    out += " FETCH FIRST " + std::to_string(most_rows) + " ROWS ONLY";
  }
  return out;
}

std::string DataRequest::insert(const std::vector<SqlColumn>& list) const {
  std::string names;
  std::string marks;
  for (const auto& column : list) {
    names += (names.empty() ? "" : ", ") + sql_name(column.name);
    marks += marks.empty() ? "?" : ", ?";
  }
  return "INSERT INTO " + table_sql() + " (" + names + ") VALUES (" + marks + ")";
}

std::string DataRequest::create(const std::vector<SqlColumn>& list) const {
  std::string text;
  for (const auto& column : list) {
    text += (text.empty() ? "" : ", ") + sql_name(column.name) + " " + sql_type(column);
  }
  return "CREATE TABLE " + TableName::parse(table).sql() + " (" + text + ")";
}

}  // namespace openpcomm
