// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/drda_data.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

#include "openpcomm/codepage.h"
#include "openpcomm/ddm.h"
#include "openpcomm/transfer_text.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

// The types of DRDA. An odd number is the same type with NULL.
enum DrdaType {
  kInteger4 = 0x02,
  kInteger2 = 0x04,
  kInteger1 = 0x06,
  kFloat8 = 0x0a,
  kFloat4 = 0x0c,
  kPacked = 0x0e,
  kZoned = 0x10,
  kInteger8 = 0x16,
  kRowId = 0x1e,
  kDate = 0x20,
  kTime = 0x22,
  kTimestamp = 0x24,
  kFixedBytes = 0x26,
  kVariableBytes = 0x28,
  kLongBytes = 0x2a,
  kFixedText = 0x30,
  kVariableText = 0x32,
  kLongText = 0x34,
  kFixedDouble = 0x36,
  kVariableDouble = 0x38,
  kLongDouble = 0x3a,
  kFixedMixed = 0x3c,
  kVariableMixed = 0x3e,
  kLongMixed = 0x40,
  kPascalBytes = 0x44,
  kPascalText = 0x46,
  kPascalMixed = 0x48,
  kFixedBinary = 0xc0,
  kVariableBinary = 0xc2,
};

// The triplets that describe data. Each one has a length, a type and an
// identifier.
constexpr int kSimpleData = 0x70;
constexpr int kGroup = 0x76;
constexpr int kMetaData = 0x78;
constexpr int kMoreGroup = 0x7f;
constexpr std::size_t kTripletsInGroup = 84;

constexpr char kDigits[] = "0123456789ABCDEF";

/// Read a number without a sign.
std::uint64_t read_unsigned(ByteView data, bool little_endian) {
  std::uint64_t out = 0;
  for (std::size_t i = 0; i < data.size(); ++i) {
    out = out << 8 | data[little_endian ? data.size() - 1 - i : i];
  }
  return out;
}

std::int64_t read_signed(ByteView data, bool little_endian) {
  if (data.empty()) {
    return 0;
  }
  const int unused = 64 - 8 * static_cast<int>(data.size());
  return static_cast<std::int64_t>(read_unsigned(data, little_endian) << unused) >> unused;
}

/// Change a text to a floating-point number.
/// @param end  Gets the place after the number.
void read_float(const char* text, char** end, double& value) { value = std::strtod(text, end); }
void read_float(const char* text, char** end, float& value) { value = std::strtof(text, end); }

/// Add a number to a text. A floating-point number gets only the digits that
/// it needs to be the same again.
template <typename Number>
void append_number(std::string& out, Number value) {
  char text[40];
  if constexpr (std::is_floating_point_v<Number>) {
    // macOS 11 does not have std::to_chars for these types.
    using Limits = std::numeric_limits<Number>;
    Number again = 0;
    for (int digits = Limits::digits10; digits <= Limits::max_digits10; ++digits) {
      std::snprintf(text, sizeof text, "%.*g", digits, static_cast<double>(value));
      char* end = nullptr;
      read_float(text, &end, again);
      if (again == value) {
        break;
      }
    }
    out += text;
  } else {
    const auto end = std::to_chars(std::begin(text), std::end(text), value);
    out.append(text, end.ptr);
  }
}

/// Add a decimal number to a text.
/// @param digits  The function that gives the digit at a position.
/// @param precision  The number of digits.
/// @param scale   The number of digits after the decimal point.
template <typename Digits>
void append_decimal(std::string& out, const Digits& digits, int precision, int scale, bool negative) {
  std::string text;
  bool zero = true;
  for (int i = 0; i < precision; ++i) {
    if (i == precision - scale) {
      text += text.empty() ? "0." : ".";
    }
    const int digit = digits(i);
    zero = zero && digit == 0;
    // Zeros at the start are not necessary.
    if (digit != 0 || !text.empty() || i == precision - scale - 1) {
      text += kDigits[digit & 15];
    }
  }
  if (negative && !zero) {
    out += '-';
  }
  out += text;
}

void append_hex(std::string& out, ByteView data) {
  for (const auto byte : data) {
    out += kDigits[byte >> 4];
    out += kDigits[byte & 15];
  }
}

/// Return the kind of an SQL type number. The numbers are in the standard,
/// volume 1, table 5-11.
SqlKind kind_of(int type, int ccsid) {
  switch (type & ~1) {
    case 384: return SqlKind::Date;
    case 388: return SqlKind::Time;
    case 392: return SqlKind::Timestamp;
    case 448:
    case 452:
    case 456: return ccsid == CcsidDecoder::kBinary ? SqlKind::Binary : SqlKind::Text;
    case 464:
    case 468:
    case 472: return SqlKind::Text;
    case 480: return SqlKind::Float;
    case 484:
    case 488:
    case 504: return SqlKind::Decimal;
    case 492:
    case 496:
    case 500: return SqlKind::Integer;
    case 908:
    case 912: return SqlKind::Binary;
    default: return SqlKind::Other;
  }
}

/// Return the texts for the user about the most usual errors.
const char* explain(int code) {
  switch (code) {
    case -7: return "The statement has a character that is not permitted";
    case -104: return "The statement has an error at";
    case -180:
    case -181: return "A date, a time or a timestamp is not correct";
    case -204: return "The table or the object does not exist";
    case -205:
    case -206: return "The column does not exist";
    case -302: return "A value is too long or too large for its column";
    case -404:
    case -433: return "A value is too long for its column";
    case -406:
    case -413: return "A number is too large for its column";
    case -407: return "A column must have a value";
    case -501:
    case -507: return "The query is not open";
    case -530: return "A value does not agree with a different table";
    case -545: return "A value does not agree with a rule of the table";
    case -551:
    case -552: return "You do not have the authority for";
    case -601: return "The object exists already";
    case -803: return "The table already has a row with this key";
    case -805: return "The package does not exist";
    case -901:
    case -904: return "The system has a problem, or the table is in use";
    case -911:
    case -913: return "The table is in use by a different program";
    case -7008: return "The table is not permitted for this operation. Possibly it has no journal";
    default: return nullptr;
  }
}

}  // namespace

bool DrdaEnvironment::set_name(std::string_view name) {
  while (name.ends_with(' ')) {
    name.remove_suffix(1);
  }
  little_endian = name == "QTDSQLX86";
  return little_endian || name == "QTDSQL400" || name == "QTDSQLASC" || name == "QTDSQLJVM";
}

void DrdaEnvironment::set_overrides(ByteView data) {
  const DdmParameters values(data);
  const auto set = [&values](Ddm code, int& ccsid) {
    if (values.has(code)) {
      ccsid = static_cast<int>(values.number(code));
    }
  };
  set(Ddm::SingleByteCcsid, single_ccsid);
  set(Ddm::DoubleByteCcsid, double_ccsid);
  set(Ddm::MixedByteCcsid, mixed_ccsid);
}

CcsidDecoder::CcsidDecoder(int ccsid) {
  if (ccsid == kBinary || ccsid == 0) {
    form_ = Form::Binary;
  } else if (ccsid == 1208) {
    form_ = Form::Utf8;
  } else if (ccsid == 1200 || ccsid == 13488 || ccsid == 17584) {
    form_ = Form::Utf16;
  } else if (const auto* host = CodePage::find(ccsid)) {
    form_ = Form::Table;
    for (std::size_t i = 0; i < table_.size(); ++i) {
      table_[i] = host->to_unicode(static_cast<std::uint8_t>(i));
    }
  } else if (ccsid == 367 || ccsid == 819) {
    form_ = Form::Table;
    for (std::size_t i = 0; i < table_.size(); ++i) {
      table_[i] = static_cast<char32_t>(i);
    }
  } else if (const auto* local = PcCodePage::find(ccsid)) {
    form_ = Form::Table;
    for (std::size_t i = 0; i < table_.size(); ++i) {
      table_[i] = local->to_unicode(static_cast<std::uint8_t>(i));
    }
  }
}

void CcsidDecoder::append(std::string& out, ByteView data) const {
  switch (form_) {
    case Form::Binary:
      append_hex(out, data);
      break;
    case Form::Utf8:
      out.append(data.begin(), data.end());
      break;
    case Form::Utf16:
      for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
        auto unit = static_cast<char32_t>(read16(data, i));
        if (unit >= 0xd800 && unit < 0xdc00 && i + 3 < data.size()) {
          i += 2;
          unit = 0x10000 + ((unit & 0x3ff) << 10) + (static_cast<char32_t>(read16(data, i)) & 0x3ff);
        }
        append_utf8(out, unit);
      }
      break;
    case Form::Table:
      for (const auto byte : data) {
        append_utf8(out, table_[byte]);
      }
      break;
    case Form::Unknown:
      break;
  }
}

ByteView DrdaCursor::take(std::size_t size) {
  if (size > data_.size()) {
    failed_ = true;
    data_ = {};
    static constexpr std::uint8_t kZeros[8] = {};
    return size <= sizeof kZeros ? ByteView(kZeros, size) : ByteView();
  }
  const auto out = data_.first(size);
  data_ = data_.subspan(size);
  return out;
}

std::int64_t DrdaCursor::number(std::size_t size) { return read_signed(take(size), environment_.little_endian); }

std::string DrdaCursor::text(int ccsid) {
  std::string out;
  // The length always has the high byte first.
  const auto length = static_cast<std::size_t>(read_unsigned(take(2), false));
  CcsidDecoder(ccsid).append(out, take(length));
  return out;
}

std::string DrdaCursor::name() {
  const std::string mixed = text(environment_.mixed_ccsid);
  const std::string single = text(environment_.single_ccsid);
  return mixed.empty() ? single : mixed;
}

std::string SqlResult::message() const {
  if (!cause.empty()) {
    return cause;
  }
  const char* known = explain(code);
  std::string out = known != nullptr ? known : "The statement has an error";
  if (!tokens.empty()) {
    out += ": " + tokens;
  }
  return out + " (SQL" + std::to_string(code) + (state.empty() ? "" : ", SQLSTATE " + state) + ").";
}

SqlResult read_sql_result(DrdaCursor& in) {
  SqlResult out;
  if (!in.present()) {
    return out;
  }
  out.code = static_cast<int>(in.number(4));
  // Each environment has the state in its code page for single bytes.
  const auto state = in.take(5);
  const bool ebcdic = !state.empty() && state[0] >= 0xf0;
  CcsidDecoder(ebcdic ? 500 : 367).append(out.state, state);
  in.take(8);  // The name of the program in the server.
  if (in.present()) {
    for (int i = 1; i <= 6; ++i) {
      const auto value = static_cast<int>(in.number(4));
      out.rows = i == 3 ? value : out.rows;
    }
    in.take(11);  // The warning flags.
    in.take(static_cast<std::size_t>(in.number(2)) & 0xffff);
    out.tokens = in.name();
    // The server puts X'FF' or a control character between the tokens. In
    // EBCDIC, X'FF' is the character U+009F.
    for (auto at = out.tokens.find("\xc2\x9f"); at != std::string::npos; at = out.tokens.find("\xc2\x9f")) {
      out.tokens.replace(at, 2, " ");
    }
    std::ranges::replace_if(out.tokens, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '\xff'; }, ' ');
  }
  // The program does not use the diagnostic group. It is always absent,
  // because the program does not ask for it.
  in.present();
  return out;
}

SqlResult read_sql_columns(DrdaCursor& in, std::vector<SqlColumn>& columns) {
  columns.clear();
  SqlResult out = read_sql_result(in);
  if (in.left() == 0) {
    return out;
  }
  if (in.present()) {
    in.take(12);  // The properties of the cursor.
    in.take(static_cast<std::size_t>(in.number(2)) & 0xffff);
    in.name();
  }
  const auto count = static_cast<int>(in.number(2));
  for (int i = 0; i < count && !in.failed(); ++i) {
    SqlColumn column;
    column.precision = static_cast<int>(in.number(2));
    column.scale = static_cast<int>(in.number(2));
    column.length = static_cast<int>(in.number(8));
    const auto type = static_cast<int>(in.number(2));
    const auto ccsid = static_cast<int>(read_unsigned(in.take(2), false));
    column.kind = kind_of(type, ccsid);
    column.nullable = (type & 1) != 0;
    if (column.kind == SqlKind::Decimal && column.precision == 0) {
      // Some servers have the digits only in the length.
      column.precision = column.length >> 8 & 0xff;
      column.scale = column.length & 0xff;
    }
    if (in.present()) {
      in.take(2);  // Set if the server made the name.
      column.name = in.name();
      column.label = in.name();
      in.name();
      if (in.present()) {
        // A type that the user made: its class and five names.
        in.take(4);
        in.take(static_cast<std::size_t>(in.number(2)) & 0xffff);
        in.name();
        in.name();
      }
      if (in.present()) {
        // The names of the table and its properties.
        in.take(8);
        in.take(static_cast<std::size_t>(in.number(2)) & 0xffff);
        for (int names = 0; names < 4; ++names) {
          in.name();
        }
      }
    }
    columns.push_back(std::move(column));
  }
  return out;
}

std::string DrdaRows::describe(ByteView data, const DrdaEnvironment& environment, int binary_ccsid) {
  /// A type that the server describes in the message.
  struct Type {
    int type = 0;
    int ccsid = 0;
  };
  *this = {};
  environment_ = environment;
  std::map<int, Type> changed;
  int meta = 0;
  while (data.size() >= 3) {
    const std::size_t length = data[0];
    if (length < 3 || length > data.size()) {
      break;
    }
    const auto triplet = data.first(length);
    data = data.subspan(length);
    if (triplet[1] == kMetaData && length >= 7) {
      meta = triplet[6];
    } else if (triplet[1] == kSimpleData && length >= 12) {
      changed[triplet[2]] = {.type = meta, .ccsid = read16(triplet, 6)};
    } else if (triplet[1] == kGroup || triplet[1] == kMoreGroup) {
      for (std::size_t at = 3; at + 3 <= length; at += 3) {
        const auto found = changed.find(triplet[at]);
        const Type type = found == changed.end() ? Type{.type = triplet[at], .ccsid = -1} : found->second;
        Field field{.type = type.type & ~1, .nullable = (type.type & 1) != 0, .length = read16(triplet, at + 1)};
        int ccsid = type.ccsid;
        switch (field.type) {
          case kInteger1:
          case kInteger2:
          case kInteger4:
          case kInteger8:
          case kFloat4:
          case kFloat8:
          case kPacked:
          case kZoned: break;
          case kRowId:
          case kFixedBytes:
          case kVariableBytes:
          case kLongBytes:
          case kPascalBytes: ccsid = binary_ccsid; break;
          case kFixedBinary:
          case kVariableBinary: ccsid = CcsidDecoder::kBinary; break;
          case kDate:
          case kTime:
          case kTimestamp:
          case kFixedText:
          case kVariableText:
          case kLongText:
          case kPascalText: ccsid = ccsid > 0 ? ccsid : environment.single_ccsid; break;
          case kFixedDouble:
          case kVariableDouble:
          case kLongDouble: ccsid = ccsid > 0 ? ccsid : environment.double_ccsid; break;
          case kFixedMixed:
          case kVariableMixed:
          case kLongMixed:
          case kPascalMixed: ccsid = ccsid > 0 ? ccsid : environment.mixed_ccsid; break;
          default:
            return "The program cannot receive the type of column " + std::to_string(fields_.size() + 1) +
                   ". Use the function CAST in the statement to get a different type.";
        }
        field.decoder = CcsidDecoder(ccsid > 0 ? ccsid : CcsidDecoder::kBinary);
        if (!field.decoder.valid()) {
          return "The program does not have CCSID " + std::to_string(ccsid) + " of column " +
                 std::to_string(fields_.size() + 1) + ". Use the function CAST in the statement to get CCSID 1208.";
        }
        fields_.push_back(field);
      }
    }
  }
  return fields_.empty() ? "The description of the data from the server is not correct." : "";
}

void DrdaRows::add(ByteView data) {
  data_.erase(data_.begin(), data_.begin() + static_cast<std::ptrdiff_t>(at_));
  at_ = 0;
  append(data_, data);
}

/// Return the number of bytes of a value, with its length field.
/// @param data  The data from the start of the value.
std::size_t DrdaRows::size_of(const Field& field, ByteView data) const {
  const auto length = static_cast<std::size_t>(field.length);
  const auto variable = [&data](std::size_t unit) {
    return data.size() < 2 ? 2 : 2 + unit * static_cast<std::size_t>(read16(data, 0));
  };
  switch (field.type) {
    case kPacked: return static_cast<std::size_t>(field.length >> 8) / 2 + 1;
    case kZoned: return static_cast<std::size_t>(field.length >> 8);
    case kRowId:
    case kVariableBytes:
    case kLongBytes:
    case kVariableBinary:
    case kVariableText:
    case kLongText:
    case kVariableMixed:
    case kLongMixed: return variable(1);
    case kVariableDouble:
    case kLongDouble: return variable(2);
    case kFixedDouble: return 2 * length;
    case kPascalBytes:
    case kPascalText:
    case kPascalMixed: return data.empty() ? 1 : 1 + data[0];
    default: return length;
  }
}

/// Add a value to a text.
/// @param data  The value with its length field.
void DrdaRows::read_value(const Field& field, ByteView data, std::string& out) const {
  const bool little = environment_.little_endian;
  switch (field.type) {
    case kInteger1:
    case kInteger2:
    case kInteger4:
    case kInteger8:
      append_number(out, read_signed(data, little));
      break;
    case kFloat4:
      append_number(out, std::bit_cast<float>(static_cast<std::uint32_t>(read_unsigned(data, little))));
      break;
    case kFloat8:
      append_number(out, std::bit_cast<double>(read_unsigned(data, little)));
      break;
    case kPacked: {
      const int precision = field.length >> 8;
      // The sign is in the last half byte. Thus an even number of digits has
      // a zero at the start.
      const int skip = precision % 2 == 0 ? 1 : 0;
      const auto digit = [&data, skip](int i) {
        const auto byte = data[static_cast<std::size_t>(i + skip) / 2];
        return (i + skip) % 2 == 0 ? byte >> 4 : byte & 15;
      };
      const int sign = data.back() & 15;
      append_decimal(out, digit, precision, field.length & 0xff, sign == 0x0d || sign == 0x0b);
      break;
    }
    case kZoned: {
      const int sign = data.back() >> 4;
      append_decimal(out, [&data](int i) { return data[static_cast<std::size_t>(i)] & 15; }, field.length >> 8,
                     field.length & 0xff, sign == 0x0d || sign == 0x0b || sign == 7);
      break;
    }
    case kPascalBytes:
    case kPascalText:
    case kPascalMixed:
      field.decoder.append(out, data.subspan(1));
      break;
    case kDate:
    case kFixedBytes:
    case kFixedBinary:
      field.decoder.append(out, data);
      break;
    case kFixedText:
    case kFixedDouble:
    case kFixedMixed:
      field.decoder.append(out, data);
      // The spaces at the end only fill the column.
      out.erase(out.find_last_not_of(' ') + 1);
      break;
    case kTime:
      field.decoder.append(out, data);
      std::ranges::replace(out, '.', ':');
      break;
    case kTimestamp:
      // From 2024-02-29-12.34.56.789 to 2024-02-29 12:34:56.789.
      field.decoder.append(out, data);
      if (out.size() >= 19) {
        out[10] = ' ';
        out[13] = out[16] = ':';
      }
      break;
    default:
      field.decoder.append(out, data.subspan(2));
      break;
  }
}

bool DrdaRows::next(SqlRow& row, SqlResult& result) {
  if (failed_ || at_ == data_.size()) {
    return false;
  }
  const ByteView all = ByteView(data_).subspan(at_);
  // The result is absent for a usual row. Then the row is there.
  DrdaCursor head(all, environment_);
  result = read_sql_result(head);
  if (head.failed() || head.left() == 0) {
    return false;
  }
  const bool there = head.present();
  ByteView left = all.last(head.left());
  row.resize(fields_.size());
  for (std::size_t i = 0; there && i < fields_.size(); ++i) {
    const Field& field = fields_[i];
    if (field.nullable) {
      if (left.empty()) {
        return false;
      }
      const bool absent = (left[0] & 0x80) != 0;
      left = left.subspan(1);
      if (absent) {
        row[i].reset();
        continue;
      }
    }
    const std::size_t size = size_of(field, left);
    if (size > left.size()) {
      return false;
    }
    if (row[i]) {
      row[i]->clear();
    } else {
      row[i].emplace();
    }
    if (size != 0) {
      read_value(field, left.first(size), *row[i]);
    }
    left = left.subspan(size);
  }
  if (!there) {
    row.clear();
  }
  at_ = data_.size() - left.size();
  return true;
}

DrdaParameters::DrdaParameters(const std::vector<SqlColumn>& columns) : columns_(columns) {
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    if (i % kTripletsInGroup == 0) {
      const std::size_t count = std::min(columns_.size() - i, kTripletsInGroup);
      descriptor_.push_back(static_cast<std::uint8_t>(3 * count + 3));
      descriptor_.push_back(i == 0 ? kGroup : kMoreGroup);
      descriptor_.push_back(i == 0 ? 0xd0 : 0x00);
    }
    int type = kVariableMixed;
    int length = 0x7fff;
    switch (columns_[i].kind) {
      case SqlKind::Integer: type = kInteger8; length = 8; break;
      case SqlKind::Float: type = kFloat8; length = 8; break;
      case SqlKind::Decimal: type = kPacked; length = columns_[i].precision << 8 | columns_[i].scale; break;
      case SqlKind::Binary: type = kVariableBytes; break;
      default: break;
    }
    descriptor_.push_back(static_cast<std::uint8_t>(type | 1));
    append16(descriptor_, length);
  }
  // One row with one group.
  append(descriptor_, Bytes{0x06, 0x71, 0xe4, 0xd0, 0x00, 0x01});
}

namespace {

/// Add a decimal number in packed format.
/// @return False if the text is not a number, or if it has too many digits.
bool append_packed(Bytes& out, std::string_view text, int precision, int scale) {
  const bool negative = text.starts_with('-');
  if (negative || text.starts_with('+')) {
    text.remove_prefix(1);
  }
  const std::size_t point = std::min(text.find('.'), text.size());
  std::string_view whole = text.substr(0, point);
  std::string_view part = point == text.size() ? std::string_view() : text.substr(point + 1);
  while (whole.starts_with('0')) {
    whole.remove_prefix(1);
  }
  while (static_cast<int>(part.size()) > scale && part.ends_with('0')) {
    part.remove_suffix(1);
  }
  const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
  if (text.size() <= (point == text.size() ? 0U : 1U) || static_cast<int>(whole.size()) > precision - scale ||
      static_cast<int>(part.size()) > scale || !std::ranges::all_of(whole, is_digit) ||
      !std::ranges::all_of(part, is_digit)) {
    return false;
  }
  std::string digits(static_cast<std::size_t>(precision - scale) - whole.size(), '0');
  digits.append(whole).append(part).append(static_cast<std::size_t>(scale) - part.size(), '0');
  if (digits.size() % 2 == 0) {
    digits.insert(digits.begin(), '0');
  }
  int half = 0;
  for (std::size_t i = 0; i < digits.size(); ++i) {
    if (i % 2 == 0) {
      half = (digits[i] - '0') << 4;
    } else {
      out.push_back(static_cast<std::uint8_t>(half | (digits[i] - '0')));
    }
  }
  out.push_back(static_cast<std::uint8_t>(half | (negative ? 0x0d : 0x0c)));
  return true;
}

/// Add a number with the high byte first.
void append64(Bytes& out, std::uint64_t value) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

/// Read a complete text as a number.
template <typename Number>
bool parse(std::string_view text, Number& value) {
  if (text.starts_with('+')) {
    text.remove_prefix(1);
  }
  if constexpr (std::is_floating_point_v<Number>) {
    // The function also knows texts such as "inf" and hexadecimal numbers.
    if (text.empty() || text.find_first_not_of("0123456789.eE+-") != std::string_view::npos) {
      return false;
    }
    const std::string copy(text);
    char* end = nullptr;
    read_float(copy.c_str(), &end, value);
    return end == copy.c_str() + copy.size() && std::isfinite(value);
  } else {
    const auto end = std::from_chars(text.data(), text.data() + text.size(), value);
    return end.ec == std::errc() && end.ptr == text.data() + text.size();
  }
}

/// Read hexadecimal digits.
bool parse_hex(std::string_view text, Bytes& out) {
  const auto digit = [](char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
  };
  if (text.size() % 2 != 0) {
    return false;
  }
  for (std::size_t i = 0; i < text.size(); i += 2) {
    if (digit(text[i]) < 0 || digit(text[i + 1]) < 0) {
      return false;
    }
    out.push_back(static_cast<std::uint8_t>(digit(text[i]) << 4 | digit(text[i + 1])));
  }
  return true;
}

/// Add a value to the data of a row.
/// @return False if the value is not correct for the column.
bool append_value(Bytes& out, const SqlColumn& column, std::string_view text) {
  switch (column.kind) {
    case SqlKind::Integer: {
      std::int64_t value = 0;
      if (!parse(text, value)) {
        return false;
      }
      append64(out, static_cast<std::uint64_t>(value));
      return true;
    }
    case SqlKind::Float: {
      double value = 0;
      if (!parse(text, value)) {
        return false;
      }
      append64(out, std::bit_cast<std::uint64_t>(value));
      return true;
    }
    case SqlKind::Decimal: return append_packed(out, text, column.precision, column.scale);
    case SqlKind::Binary: {
      Bytes data;
      if (!parse_hex(text, data) || data.size() > 0x7fff) {
        return false;
      }
      append16(out, static_cast<int>(data.size()));
      append(out, data);
      return true;
    }
    default:
      if (text.size() > 0x7fff) {
        return false;
      }
      append16(out, static_cast<int>(text.size()));
      out.insert(out.end(), text.begin(), text.end());
      return true;
  }
}

}  // namespace

int DrdaParameters::write(const SqlRow& row, Bytes& out) const {
  out.push_back(0x00);  // The row is there.
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    if (!row[i]) {
      out.push_back(0xff);
      continue;
    }
    out.push_back(0x00);
    if (!append_value(out, columns_[i], *row[i])) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

}  // namespace openpcomm
