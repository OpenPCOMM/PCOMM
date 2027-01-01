// SPDX-License-Identifier: AGPL-3.0-only
// The public documents do not have the formats of IND$FILE. This code uses
// the information in the source code of x3270 (Common/ft_dft.c and
// Common/ft_cut.c, https://github.com/pmattes/x3270).
#include "openpcomm/ind_file.h"

#include <algorithm>
#include <string_view>

#include "ds3270.h"
#include "ind_file_tables.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

using namespace tables;

// ---------------------------------------------------------------------------
// The command

std::string IndFileOptions::command(const std::string& program, bool send, const std::string& name) const {
  const bool tso = host == Host::Tso, cics = host == Host::Cics;
  std::string out = program + (send ? " PUT " : " GET ") + name + (tso ? "" : " (");
  const auto add = [&out](const std::string& word) { out += (out.ends_with('(') ? "" : " ") + word; };
  // TSO has a value in parentheses, and CMS has a space before it.
  const auto add_value = [&](const std::string& word, const std::string& value) {
    add(word + (tso ? "(" + value + ")" : " " + value));
  };
  const auto add_number = [&](const std::string& word, int value) {
    if (value > 0) {
      add_value(word, std::to_string(value));
    }
  };
  if (text) {
    add("ASCII");
  } else if (cics) {
    add("BINARY");
  }
  if (text && lines) {
    add("CRLF");
  } else if (cics) {
    add("NOCRLF");
  }
  if (send && append) {
    add("APPEND");
  } else if (send && !cics) {
    if (format != RecordFormat::Default && (tso || format != RecordFormat::Undefined)) {
      add_value("RECFM", format == RecordFormat::Fixed ? "F" : format == RecordFormat::Variable ? "V" : "U");
    }
    add_number("LRECL", record_length);
    if (tso) {
      add_number("BLKSIZE", block_size);
      if (space != Space::Default && primary > 0) {
        add_value("SPACE", std::to_string(primary) + (secondary > 0 ? "," + std::to_string(secondary) : ""));
        if (space == Space::Blocks) {
          add_number("AVBLOCK", average_block);
        } else {
          add(space == Space::Tracks ? "TRACKS" : "CYLINDERS");
        }
      }
    }
  }
  if (!other.empty()) {
    add(other);
  }
  if (out.ends_with(" (")) {
    out.resize(out.size() - 2);
  }
  return out;
}

// ---------------------------------------------------------------------------
// CutCode

namespace {

constexpr int kZeroTable = 2;  ///< The table with the byte 0, as the second character.
const std::uint8_t* const kCharacters = kCutTables[0].bytes;

/// Find a byte in a table.
/// @return The place, or no value.
std::optional<int> find_byte(const CutTable& table, std::uint8_t byte) {
  const auto* const end = std::end(table.bytes);
  const auto* const found = std::find(std::begin(table.bytes), end, byte);
  return found == end ? std::nullopt : std::optional(static_cast<int>(found - table.bytes));
}

}  // namespace

void CutCode::encode(Bytes& out, std::uint8_t byte) {
  // The tables have 0 also for a character without a byte.
  const auto in = [byte](int table) -> std::optional<int> {
    return byte != 0 ? find_byte(kCutTables[table], byte) : table == kZeroTable ? std::optional(1) : std::nullopt;
  };
  std::optional<int> place = table_ < 0 ? std::nullopt : in(table_);
  for (int table = 0; !place; ++table) {
    if ((place = in(table))) {
      table_ = table;
      out.push_back(kCutTables[table].selector);
    }
  }
  out.push_back(kCharacters[*place]);
}

std::optional<Bytes> CutCode::decode(ByteView characters) {
  Bytes out;
  for (const std::uint8_t character : characters) {
    if (const auto* const found = std::ranges::find(kCutTables, character, &CutTable::selector); found != std::end(kCutTables)) {
      table_ = static_cast<int>(found - kCutTables);
      continue;
    }
    const auto place = find_byte(kCutTables[0], character);
    if (!place || table_ < 0) {
      return std::nullopt;
    }
    const std::uint8_t byte = kCutTables[table_].bytes[*place];
    if (byte == 0 && !(table_ == kZeroTable && *place == 1)) {
      return std::nullopt;
    }
    out.push_back(byte);
  }
  return out;
}

namespace {

/// The characters for the numbers 0 to 63, in EBCDIC.
constexpr std::uint8_t kDigits[] = {
    0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
    0x98, 0x99, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0x50, 0x60, 0x4b, 0x6b, 0x7a, 0x4e,
    0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7,
    0xd8, 0xd9, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5};

}  // namespace

std::uint8_t CutCode::digit(int value) { return kDigits[value & 0x3f]; }

int CutCode::value(std::uint8_t digit) {
  const auto* const found = std::ranges::find(kDigits, digit);
  return found == std::end(kDigits) ? 0 : static_cast<int>(found - kDigits);
}

// ---------------------------------------------------------------------------
// The file

IndFileTransfer::IndFileTransfer(const Options& options, std::unique_ptr<TransferFile> file)
    : ScreenTransfer(std::move(file), options.timeout),
      options_(options),
      command_(options.file.command(options.program, options.send, options.host_name)),
      text_(options.text) {
  options_.packet_size = std::clamp(options.packet_size, kSmallestPacket, kLargestPacket);
}

/// Return the next data for the host.
/// @param size  The largest number of bytes.
/// @return No bytes at the end, and no value if there is an error.
std::optional<Bytes> IndFileTransfer::next_data(std::size_t size) {
  constexpr std::size_t kPart = 16384;
  while (!end_ && waiting_.size() - used_ < size) {
    const auto part = read(kPart);
    if (!part) {
      return std::nullopt;
    }
    end_ = part->empty();
    waiting_.erase(waiting_.begin(), waiting_.begin() + static_cast<std::ptrdiff_t>(std::exchange(used_, 0)));
    append(waiting_, options_.file.text ? text_.to_host(*part, end_) : *part);
  }
  const auto from = waiting_.begin() + static_cast<std::ptrdiff_t>(used_);
  const std::size_t count = std::min(size, waiting_.size() - used_);
  used_ += count;
  return Bytes(from, from + static_cast<std::ptrdiff_t>(count));
}

/// Write data from the host to the file.
bool IndFileTransfer::store(ByteView data) { return write(options_.file.text ? text_.to_local(data) : Bytes(data.begin(), data.end())); }

/// End the transfer with the last text of the host.
void IndFileTransfer::finish(const std::string& host_text) {
  if (state() == State::Stopping) {
    fail("You stopped the transfer.");
  } else if (!cause_.empty()) {
    fail(cause_);
  } else if (host_text.starts_with("TRANS03") || host_text.starts_with("TRANS04")) {
    // The second number is for a file with records that the host divided.
    complete(host_text);
  } else {
    fail(host_text.empty() ? "The host stopped the transfer." : host_text);
  }
}

// ---------------------------------------------------------------------------
// The method with structured fields

namespace {

/// The requests of the host and the answers.
enum FieldCode : std::uint16_t {
  kOpen = 0x0012,
  kOpened = 0x0009,
  kClose = 0x4112,
  kClosed = 0x4109,
  kSetCursor = 0x4511,
  kGet = 0x4611,
  kGetData = 0x4605,
  kInsert = 0x4711,
  kInsertData = 0x4704,
  kInserted = 0x4705,
};
constexpr int kRecordNumber = 0x6306, kError = 0x6904, kNotCompressed = 0xc080;
constexpr int kEndOfFile = 0x2200, kCannotDo = 0x0100;
constexpr std::uint8_t kBeginData = 0x61;
constexpr std::size_t kDataHeader = 5;  ///< The bytes from kNotCompressed to the length of the data.

/// Make a record with one field Data Transfer.
/// @param numbers  The first numbers of the field.
/// @param rest     The data after them.
Bytes field_record(std::initializer_list<int> numbers, ByteView rest = {}) {
  Bytes out{ds3270::kStructuredField};
  append16(out, static_cast<int>(3 + 2 * numbers.size() + rest.size()));
  out.push_back(ds3270::kDataTransfer);
  for (const int number : numbers) {
    append16(out, number);
  }
  append(out, rest);
  return out;
}

/// Make the answer for a request that is not possible.
Bytes error_record(int request, int cause) { return field_record({(request & 0xff00) | 0x08, kError, cause}); }

/// Return the text of a message without the spaces and the end sign.
std::string clean_message(std::string text) {
  text.resize(std::min(text.find('$'), text.size()));
  text.resize(text.find_last_not_of(std::string_view(" \0", 2)) + 1);
  return text;
}

}  // namespace

Bytes IndFileTransfer::refuse_field(ByteView data) {
  const int request = data.size() < 2 ? 0 : read16(data, 0);
  switch (request) {
    case kClose: return field_record({kClosed});
    case kOpen:
    case kGet:
    case kInsertData: return error_record(request, kCannotDo);
    default: return {};
  }
}

Bytes IndFileTransfer::receive_field(ByteView data) {
  answered();
  const int request = data.size() < 2 ? 0 : read16(data, 0);
  switch (request) {
    case kOpen: return open_field(data);
    case kInsertData: return insert_field(data);
    case kGet: return get_field();
    case kClose: return field_record({kClosed});
    // The two other requests only announce a request with data.
    case kInsert:
    case kSetCursor: return {};
    default: return refuse_field(data);
  }
}

/// Open the file, or the message that comes after it.
Bytes IndFileTransfer::open_field(ByteView data) {
  constexpr std::string_view kMessage = "FT:MSG";
  message_open_ = std::ranges::search(data, kMessage).size() != 0;
  record_ = 1;
  if (!message_open_) {
    start();
  }
  return field_record({kOpened});
}

/// Use data of the host.
Bytes IndFileTransfer::insert_field(ByteView data) {
  constexpr std::size_t kStart = 2 + kDataHeader;
  const auto length = data.size() < kStart ? 0 : static_cast<std::size_t>(read16(data, 5));
  if (length < kDataHeader || length - kDataHeader > data.size() - kStart) {
    cause_ = "The host sent data that is not correct.";
    return error_record(kInsertData, kCannotDo);
  }
  const ByteView content = data.subspan(kStart, length - kDataHeader);
  if (message_open_) {
    finish(clean_message(std::string(content.begin(), content.end())));
  } else if (state() == State::Stopping) {
    return error_record(kInsertData, kCannotDo);
  } else if (options_.send || !store(content)) {
    cause_ = "The program cannot write the file.";
    return error_record(kInsertData, kCannotDo);
  }
  const auto number = static_cast<int>(record_++);
  return field_record({kInserted, kRecordNumber, number >> 16, number});
}

/// Send the next data to the host.
Bytes IndFileTransfer::get_field() {
  if (state() == State::Stopping) {
    return error_record(kGet, kCannotDo);
  }
  constexpr std::size_t kOverhead = 27;  // x3270 also keeps this distance.
  const auto content = options_.send ? next_data(static_cast<std::size_t>(options_.packet_size) - kOverhead) : std::nullopt;
  if (!content) {
    cause_ = "The program cannot read the file.";
    return error_record(kGet, kCannotDo);
  }
  if (content->empty()) {
    return error_record(kGet, kEndOfFile);
  }
  Bytes rest{kBeginData};
  append16(rest, static_cast<int>(content->size() + kDataHeader));
  append(rest, *content);
  const auto number = static_cast<int>(record_++);
  return field_record({kGetData, kRecordNumber, number >> 16, number, kNotCompressed}, rest);
}

// ---------------------------------------------------------------------------
// The method with the screen

namespace {

/// The places on the screen, which always has 24 rows with 80 columns here.
enum Place : int {
  kFrame = 0,          ///< The type of the screen.
  kStatus = 2,         ///< The status of a control screen.
  kMessage = 4,        ///< The text of a control screen.
  kDataField = 1,      ///< The attribute before the data for the host.
  kSequence = 3,       ///< The number of a request.
  kCheck = 4,          ///< The check of the data for the host. Its length and the data come after it.
  kSent = 7,           ///< The data for the host.
  kHostSequence = 1,   ///< The number of a screen with data.
  kHostLength = 3,     ///< The length of the data of the host.
  kHostData = 5,       ///< The data of the host.
  kAnswer = 1914,      ///< The field for an answer without data.
  kLastField = 1919,   ///< The attribute that each screen of the transfer has.
};
constexpr std::uint8_t kControl = 0xc3, kRequest = 0xc2, kData = 0xc1, kRepeat = 0x4c;
constexpr int kAccepted = 0x8181, kCompleted = 0x8189, kFileError = 0x8194, kLineError = 0x8198;
constexpr std::uint8_t kLastData[] = {0x5c, 0xa9};
constexpr int kMessageLength = 80;

}  // namespace

std::optional<Key> IndFileTransfer::receive_screen(Screen3270& screen) {
  if (screen.size() <= kLastField || !screen.is_attribute(kLastField)) {
    return std::nullopt;
  }
  const FieldAttribute last{screen.field_attribute(kLastField)};
  if (!last.is_protected() || !last.is_numeric()) {
    return std::nullopt;
  }
  answered();
  switch (screen.code(kFrame)) {
    case kControl: return control_screen(screen);
    case kRequest: return request_screen(screen);
    case kData: return data_screen(screen);
    case kRepeat: return stop_screen(screen, kLineError, "The host did not get the data correctly.");
    default: return stop_screen(screen, kLineError, "The host sent a screen that is not correct.");
  }
}

/// Return the message on a control screen.
std::string IndFileTransfer::message_on(const Screen3270& screen) const {
  std::string text;
  for (int i = 0; i < kMessageLength; ++i) {
    const char32_t character = options_.text.host->to_unicode(screen.code(kMessage + i));
    append_utf8(text, character < U' ' ? U' ' : character);
  }
  return clean_message(text);
}

/// Do a control screen: the start or the end of the transfer.
Key IndFileTransfer::control_screen(Screen3270& screen) {
  switch (screen.code(kStatus) << 8 | screen.code(kStatus + 1)) {
    case kAccepted:
      code_ = {};
      start();
      break;
    case kCompleted: complete(message_on(screen)); break;
    case kFileError:
    case kLineError: finish(message_on(screen)); break;
    default: return stop_screen(screen, kLineError, "The host sent a status that is not correct.");
  }
  return Key::Enter;
}

/// Write the next data for the host on the screen.
Key IndFileTransfer::request_screen(Screen3270& screen) {
  if (state() == State::Stopping) {
    return stop_screen(screen, kFileError, {});
  }
  constexpr std::size_t kSpace = kLastField - kSent;
  Bytes characters;
  // A byte needs a maximum of two characters.
  while (characters.size() + 2 <= kSpace) {
    const auto content = options_.send ? next_data((kSpace - characters.size()) / 2) : std::nullopt;
    if (!content) {
      return stop_screen(screen, kFileError, "The program cannot read the file.");
    }
    if (content->empty()) {
      break;
    }
    for (const std::uint8_t byte : *content) {
      code_.encode(characters, byte);
    }
  }
  if (characters.empty()) {
    characters.assign(std::begin(kLastData), std::end(kLastData));
  }
  int check = 0;
  for (const std::uint8_t character : characters) {
    check ^= character;
  }
  const auto length = static_cast<int>(characters.size());
  const std::uint8_t header[] = {CutCode::digit(check), CutCode::digit(length >> 6), CutCode::digit(length)};
  screen.hide_field(kDataField);
  screen.put_codes(kCheck, header);
  screen.put_codes(kSent, characters);
  return Key::Enter;
}

/// Write the data on the screen to the file.
Key IndFileTransfer::data_screen(Screen3270& screen) {
  if (state() == State::Stopping) {
    return stop_screen(screen, kFileError, {});
  }
  const int length = CutCode::value(screen.code(kHostLength)) << 6 | CutCode::value(screen.code(kHostLength + 1));
  if (length > kAnswer - kHostData) {
    return stop_screen(screen, kLineError, "The host sent a length that is not correct.");
  }
  Bytes characters;
  for (int i = 0; i < length; ++i) {
    characters.push_back(screen.code(kHostData + i));
  }
  if (std::ranges::equal(characters, kLastData)) {
    return Key::Enter;
  }
  const auto content = code_.decode(characters);
  if (!content) {
    return stop_screen(screen, kLineError, "The host sent data that is not correct.");
  }
  return options_.send || !store(*content) ? stop_screen(screen, kFileError, "The program cannot write the file.") : Key::Enter;
}

/// Ask the host to stop.
/// @param reason  The status for the host.
/// @param cause   The text for the user, or no text if the user stopped it.
Key IndFileTransfer::stop_screen(Screen3270& screen, int reason, const std::string& cause) {
  cause_ = cause;
  const int sequence = screen.code(kFrame) == kRequest ? kSequence : kHostSequence;
  const std::uint8_t answer[] = {kControl, screen.code(sequence), static_cast<std::uint8_t>(reason >> 8),
                                 static_cast<std::uint8_t>(reason)};
  screen.put_codes(kAnswer + 1, answer);
  return Key::Pf2;
}

}  // namespace openpcomm
