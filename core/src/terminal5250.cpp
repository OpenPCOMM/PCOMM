// SPDX-License-Identifier: AGPL-3.0-only
// The commands from the host. The manual is the IBM 5494 Remote Control
// Unit Functions Reference (SC30-3533), chapter 12. terminal5250_keys.cpp
// has the keys.
#include "openpcomm/terminal5250.h"

#include <algorithm>

#include "openpcomm/archive.h"
#include "display_writer5250.h"

namespace openpcomm {

using namespace ds5250;

namespace {

constexpr ScreenSize kNormalSize = {24, 80}, kWideSize = {27, 132};

// Structured fields of the commands for structured fields.
constexpr std::uint8_t kStructureClass = 0xd9, kQuery = 0x70, kCustomize = 0x71, kQueryState = 0x72;

/// The first byte of a saved screen. Change it when the format changes.
constexpr std::uint8_t kImageVersion = 1;

/// Add a row and a column to data for the host.
void append_position(Bytes& out, int position, int columns) {
  out.push_back(static_cast<std::uint8_t>(position / columns + 1));
  out.push_back(static_cast<std::uint8_t>(position % columns + 1));
}

/// Save or restore a value that can be empty.
/// @param archive  The archive.
/// @param item     The value.
/// @param each     The function that saves or restores the value.
template <typename T, typename Each>
void archive_optional(Archive& archive, std::optional<T>& item, Each each) {
  bool has_value = item.has_value();
  archive.value(has_value);
  if (archive.loading()) {
    item = has_value ? std::optional<T>(T{}) : std::nullopt;
  }
  if (item) {
    each(*item);
  }
}

}  // namespace

std::span<const Model5250> Model5250::all() {
  static constexpr Model5250 kModels[] = {
      {"3179-2", true, false, true},   {"3477-FC", true, true, true},    {"3477-FG", false, true, true},
      {"3180-2", false, true, true},   {"3196-A1", false, false, true},  {"5251-11", false, false, false},
      {"5291-1", false, false, false}, {"5292-2", true, false, false},
      // These two are for Japanese, Korean and Chinese.
      {"5555-C01", true, true, true}, {"5555-B01", false, true, true},
  };
  return kModels;
}

const Model5250* Model5250::find(std::string_view name) {
  const auto models = all();
  const auto found = std::ranges::find(models, name, &Model5250::name);
  return found == models.end() ? nullptr : &*found;
}

Terminal5250::Terminal5250(Options options)
    : options_(options),
      sizes_(options.model.wide ? std::vector{kNormalSize, kWideSize} : std::vector{kNormalSize}),
      screen_(kNormalSize, *options.codepage, options.model.color) {}

void Terminal5250::reset() {
  clear_unit(kNormalSize);
  system_request_ = {};
  output_.clear();
  message_waiting_ = alarm_ = false;
  buffering_ = kKeepKeys;
  cursor_style_ = 0;
}

std::optional<Record5250> Terminal5250::take_output() {
  if (output_.empty()) {
    return std::nullopt;
  }
  Record5250 out = std::move(output_.front());
  output_.pop_front();
  return out;
}

void Terminal5250::send(Bytes data, Opcode5250 opcode, std::uint8_t flags) {
  output_.push_back({opcode, flags, std::move(data)});
}

/// Tell the host that its data has an error.
void Terminal5250::send_error(std::uint32_t sense) {
  Bytes data;
  append16(data, static_cast<int>(sense >> 16));
  append16(data, static_cast<int>(sense & 0xffff));
  send(std::move(data), Opcode5250::None, record_flag::kError);
}

// ---------------------------------------------------------------------------
// Records and commands

void Terminal5250::receive(const Record5250& record) {
  first_event_.reset();
  partial_image_.reset();
  // The system request line has its own cursor.
  const bool in_line = in_system_request();
  if (in_line) {
    screen_.set_cursor(system_request_.cursor);
  }
  switch (record.opcode) {
    case Opcode5250::MessageLightOn: message_waiting_ = true; break;
    case Opcode5250::MessageLightOff: message_waiting_ = false; break;
    case Opcode5250::CancelInvite:
      pending_read_.reset();
      send({}, Opcode5250::CancelInvite);
      break;
    default: break;
  }
  try {
    for (Reader5250 in(record.data); !in.at_end();) {
      command(in);
    }
  } catch (const DataStreamError& error) {
    send_error(error.sense);
  }
  if (partial_image_) {
    send(std::move(*partial_image_), Opcode5250::SaveScreen);
    partial_image_.reset();
  }
  if (in_line && in_system_request()) {
    system_request_.cursor = screen_.cursor();
    show_system_request();
  }
  update_controls();
  if (waiting_event_ && !locked_ && state_ == State::Normal) {
    const auto [button, position] = *std::exchange(waiting_event_, std::nullopt);
    button_event(button, position);
  }
}

/// Do one command and its data.
void Terminal5250::command(Reader5250& in) {
  require(in.byte() == kEscape, sense::kNoEscape);
  const std::uint8_t code = in.byte();
  const auto stop_after_partial_save = [this] { require(!partial_image_, sense::kReadAfterSave); };
  switch (code) {
    case command::kClearUnit: clear_unit(kNormalSize); break;
    case command::kClearUnitAlternate: {
      require(options_.model.wide, sense::kBadCommand);
      require(in.byte() == 0, sense::kBadClearUnitAlternate);
      clear_unit(kWideSize);
      break;
    }
    case command::kClearFormat: clear_format(); break;
    case command::kWriteToDisplay: write_to_display(in); break;
    case command::kWriteErrorCode: write_error(in, false); break;
    case command::kWriteErrorCodeWindow: write_error(in, true); break;
    case command::kRoll: roll(in); break;
    case command::kReadInput:
    case command::kReadModified:
    case command::kReadModifiedAlternate:
      pending_read_ = PendingRead{code, in.byte(), 0};
      pending_read_->control2 = in.byte();
      serve();
      break;
    case command::kReadImmediate:
    case command::kReadImmediateAlternate:
      stop_after_partial_save();
      read_fields(code == command::kReadImmediate ? ReadFormat5250::All : ReadFormat5250::Alternate,
                  request_.value_or(Request{0, true}));
      break;
    case command::kReadScreen:
    case command::kReadScreenPrint: read_screen(false); break;
    case command::kReadScreenExtended:
    case command::kReadScreenPrintExtended: read_screen(true); break;
    case command::kSaveScreen:
      stop_after_partial_save();
      save(false);
      break;
    case command::kSavePartial: {
      constexpr std::size_t kWindow = 5;
      in.take(kWindow);
      stop_after_partial_save();
      save(true);
      break;
    }
    case command::kRestoreScreen:
    case command::kRestorePartial: restore(in); break;
    case command::kStructuredField:
    case command::kSingleStructuredField:
      do {
        structured_field(in.structured_field());
      } while (!in.at_end() && !in.next_is(kEscape));
      break;
    default: throw DataStreamError{sense::kBadCommand};
  }
}

/// Clear the display and all states.
void Terminal5250::clear_unit(ScreenSize size) {
  screen_.clear(size);
  state_ = State::Normal;
  error_code_ = 0;
  late_unlock_.reset();
  clear_format();
  buttons_.clear();
  waiting_event_.reset();
}

/// Remove all fields and forget all requests.
void Terminal5250::clear_format() {
  screen_.clear_format();
  screen_.set_insert_mode(false);
  lock();
  request_.reset();
  pending_read_.reset();
  forget_position();
}

void Terminal5250::write_to_display(Reader5250& in) {
  constexpr std::uint8_t kKeepCursor = 0x40;
  const std::uint8_t control1 = in.byte(), control2 = in.byte();
  use_control1(control1);
  DisplayWriter5250 writer(screen_, buttons_, [this] {
    lock();
    screen_.set_insert_mode(false);
    request_.reset();
    forget_position();
  });
  writer.write(in);
  use_control2(control2, !(control2 & kKeepCursor) && writer.cursor_order() != DisplayWriter5250::CursorOrder::Move);
}

/// Do the work of the first control character.
void Terminal5250::use_control1(std::uint8_t control) {
  enum class Fields { None, Input, All };
  struct Action {
    Fields unmark, clear;  // For clear, Input is for the fields with a change.
  };
  static constexpr Action kActions[] = {
      {Fields::None, Fields::None}, {Fields::None, Fields::None}, {Fields::Input, Fields::None},
      {Fields::All, Fields::None},  {Fields::None, Fields::Input}, {Fields::Input, Fields::All},
      {Fields::Input, Fields::Input}, {Fields::All, Fields::All},
  };
  const int number = control >> 5;
  if (number == 0) {
    return;
  }
  lock();
  request_.reset();
  const Action& action = kActions[number];
  if (action.clear != Fields::None) {
    screen_.null_fields(action.clear == Fields::Input);
  }
  if (action.unmark != Fields::None) {
    for (InputField5250& field : screen_.fields()) {
      if (action.unmark == Fields::All || !field.bypass()) {
        field.format &= static_cast<std::uint16_t>(~ffw::kModified);
      }
    }
  }
}

/// Do the work of the second control character.
/// @param control      The control character.
/// @param move_cursor  True to move the cursor if the keyboard unlocks.
void Terminal5250::use_control2(std::uint8_t control, bool move_cursor) {
  constexpr std::uint8_t kUnlock = 0x08, kAlarm = 0x04, kMessageOff = 0x02, kMessageOn = 0x01;
  alarm_ = alarm_ || control & kAlarm;
  if (control & (kMessageOn | kMessageOff)) {
    message_waiting_ = control & kMessageOn;
  }
  if (control & kUnlock) {
    unlock(move_cursor);
  }
}

void Terminal5250::lock() { locked_ = true; }

/// Let the user type again. In an error, this waits for the Reset key.
/// @param move_cursor  True to move the cursor to its home position.
void Terminal5250::unlock(bool move_cursor) {
  if (state_ == State::Error) {
    late_unlock_ = move_cursor;
    return;
  }
  if (state_ == State::ErrorHelp) {
    state_ = State::Normal;
    screen_.hide_line();
  }
  if (!std::exchange(locked_, false)) {
    return;
  }
  request_.reset();
  if (move_cursor) {
    screen_.home();
    forget_position();
  }
  for (int i = 0; i < static_cast<int>(screen_.fields().size()); ++i) {
    if (const auto& control = screen_.fields()[i].control; control && control->on_unlock()) {
      screen_.draw_control(i);
    }
  }
}

void Terminal5250::write_error(Reader5250& in, bool window) {
  int first = 0, last = screen_.columns() - 1;
  if (window) {
    first = in.byte() - 1;
    last = in.byte() - 1;
    require(first >= 0 && first < last && last < screen_.columns(), sense::kBadErrorWindow);
  }
  std::optional<int> cursor;
  if (in.next_is(kInsertCursor)) {
    in.byte();
    cursor = read_position(in, screen_.screen_size());
  }
  std::vector<Cell5250> line(static_cast<std::size_t>(last - first + 1));
  std::size_t count = 0;
  while (!in.at_end() && !in.next_is(kEscape)) {
    const std::uint8_t code = in.byte();
    if (count < line.size()) {
      line[count].code = code;
    }
    ++count;
  }
  require(cursor || count > 0, sense::kDataEnded);

  if (in_system_request()) {
    close_system_request();
  }
  if (cursor) {
    screen_.set_cursor(*cursor);
  }
  locked_ = locked_ && state_ == State::ErrorHelp;
  state_ = State::Error;
  error_code_ = 0;
  screen_.set_insert_mode(false);
  request_.reset();
  screen_.show_line(error_row() * screen_.columns() + first, std::move(line));
}

void Terminal5250::roll(Reader5250& in) {
  constexpr std::uint8_t kDown = 0x80, kCount = 0x1f;
  const std::uint8_t control = in.byte();
  const int top = in.byte(), bottom = in.byte(), count = control & kCount;
  require(top >= 1 && bottom <= screen_.rows() && top < bottom && count <= bottom - top, sense::kBadRoll);
  screen_.roll(top - 1, bottom - 1, control & kDown ? count : -count);
}

// ---------------------------------------------------------------------------
// The commands that read

/// Answer the Read command that waits, if there is a request of the user.
void Terminal5250::serve() {
  if (!pending_read_ || !request_) {
    return;
  }
  const PendingRead read = *std::exchange(pending_read_, std::nullopt);
  Request request = *std::exchange(request_, std::nullopt);
  const ReadFormat5250 format = read.command == command::kReadInput      ? ReadFormat5250::All
                                : read.command == command::kReadModified ? ReadFormat5250::Modified
                                                                         : ReadFormat5250::Alternate;
  // Read Input Fields gets all fields, but only after a change.
  request.with_data = request.with_data && (format != ReadFormat5250::All || screen_.any_modified());
  read_fields(format, request);
  constexpr std::uint8_t kKeepCursor = 0x40;
  use_control1(read.control1);
  use_control2(read.control2, !(read.control2 & kKeepCursor));
}

/// Send the cursor, the key and the fields.
void Terminal5250::read_fields(ReadFormat5250 format, const Request& request) {
  Bytes out;
  append_position(out, screen_.cursor(), screen_.columns());
  out.push_back(request.aid);
  if (request.second_aid != 0) {
    append_position(out, request.first_position, screen_.columns());
    out.push_back(request.second_aid);
  }
  if (request.with_data) {
    const auto fields = screen_.read_fields(format);
    if (!fields) {
      send_error(sense::kBadOrder);
      return;
    }
    append(out, *fields);
  }
  send(std::move(out));
}

/// Send all positions of the screen.
/// @param extended  True to send the extended attributes and to remove the
///                  nulls at the end of each row.
void Terminal5250::read_screen(bool extended) {
  constexpr std::uint8_t kAttributeEscape = 0x10;
  Bytes out;
  for (int row = 0; row < screen_.rows(); ++row) {
    std::size_t end = out.size();
    for (int column = 0; column < screen_.columns(); ++column) {
      const Cell5250& cell = screen_.cell(row * screen_.columns() + column);
      if (extended && cell.primary != 0) {
        append(out, Bytes{kAttributeEscape, kPrimaryPlane, cell.primary});
      }
      if (extended && cell.color != 0) {
        append(out, Bytes{kAttributeEscape, kColorPlane, cell.color});
      }
      if (extended && cell.double_byte != 0) {
        append(out, Bytes{kAttributeEscape, kIdeographicPlane, cell.double_byte});
      }
      out.push_back(cell.code);
      if (cell.code != 0 || cell.primary != 0 || cell.color != 0 || cell.double_byte != 0) {
        end = out.size();
      }
    }
    if (extended) {
      out.resize(end);
      out.push_back(kEndOfRow);
    }
  }
  send(std::move(out));
}

// ---------------------------------------------------------------------------
// The saved screen

/// Save or restore everything that the user can see.
void Terminal5250::archive(Archive& archive) {
  screen_.archive(archive, sizes_);
  archive.value(state_);
  archive.value(locked_);
  archive.value(error_code_);
  archive.value(exit_required_);
  archive.value(active_field_);
  archive_optional(archive, late_unlock_, [&](bool& item) { archive.value(item); });
  archive_optional(archive, pending_read_, [&](PendingRead& read) {
    archive.value(read.command);
    archive.value(read.control1);
    archive.value(read.control2);
  });
  archive_optional(archive, request_, [&](Request& request) {
    archive.value(request.aid);
    archive.value(request.with_data);
    archive.value(request.second_aid);
    archive.value(request.first_position);
  });
  archive.list(buttons_, [&](MouseButton5250& button) {
    archive.value(button.flags);
    archive.value(button.first);
    archive.value(button.second);
    archive.value(button.aid);
  });
  // The error line.
  int start = screen_.line_start();
  std::vector<Cell5250> line = screen_.line();
  archive.list(line, [&](Cell5250& cell) { archive.value(cell.code); });
  archive.range(start, 0, screen_.size() - static_cast<int>(line.size()));
  if (archive.loading()) {
    screen_.show_line(start, std::move(line));
  }
}

/// Return the saved screen. The first two bytes are its length.
Bytes Terminal5250::image() {
  // The system request line is not a part of the screen.
  const bool in_line = in_system_request();
  const SystemRequestLine line = system_request_;
  if (in_line) {
    close_system_request();
  }
  Archive saved;
  archive(saved);
  if (in_line) {
    state_ = State::SystemRequest;
    system_request_ = line;
  }
  const Bytes content = saved.take();
  Bytes out;
  append16(out, static_cast<int>(content.size()) + 3);
  out.push_back(kImageVersion);
  append(out, content);
  return out;
}

void Terminal5250::save(bool partial) {
  Bytes out = {kEscape, partial ? command::kRestorePartial : command::kRestoreScreen};
  append(out, image());
  if (partial) {
    partial_image_ = std::move(out);  // The host receives it after the other commands.
  } else {
    send(std::move(out), Opcode5250::SaveScreen);
  }
}

void Terminal5250::restore(Reader5250& in) {
  constexpr int kHeader = 3;
  const int length = in.number16();
  require(length >= kHeader && in.byte() == kImageVersion, sense::kBadSavedScreen);
  Archive saved(in.take(static_cast<std::size_t>(length - kHeader), sense::kBadSavedScreen));
  archive(saved);
  if (!saved.ok() || !saved.at_end() || state_ > State::ErrorHelp) {
    clear_unit(kNormalSize);
    throw DataStreamError{sense::kBadSavedScreen};
  }
  drawn_cursor_ = screen_.cursor();
}

// ---------------------------------------------------------------------------
// Structured fields

void Terminal5250::structured_field(ByteView field) {
  require(field[2] == kStructureClass, sense::kBadFieldType);
  switch (field[3]) {
    case kQuery: send_query_reply(); break;
    case kQueryState: send_state_reply(); break;
    case kCustomize: customize(field); break;
    default: throw DataStreamError{sense::kBadFieldType};
  }
}

namespace {
/// The parts of the customization.
constexpr std::uint8_t kBufferingPart = 0x01, kCursorPart = 0x02;
constexpr std::size_t kCustomizeHeader = 6;
}  // namespace

/// Keep the settings from the host for the next query.
void Terminal5250::customize(ByteView field) {
  require(field.size() >= kCustomizeHeader, sense::kBadFieldLength);
  for (Reader5250 in(field.subspan(kCustomizeHeader)); !in.at_end();) {
    const ByteView minor = in.minor_structure();
    if (minor[1] == kBufferingPart) {
      buffering_ = optional_byte(minor, 3);
    } else if (minor[1] == kCursorPart) {
      cursor_style_ = optional_byte(minor, 3);
    }
  }
}

void Terminal5250::send_state_reply() {
  constexpr std::uint8_t kChange = 0x04;
  send({0, 0, aid::kInboundField, 0, 12, kStructureClass, kQueryState, 0x80, 0, 3, kBufferingPart,
        static_cast<std::uint8_t>(buffering_ | kChange), 3, kCursorPart, cursor_style_});
}

/// Tell the host which functions the terminal has (RFC 1205, section 5.3).
void Terminal5250::send_query_reply() {
  constexpr std::size_t kLength = 61;
  constexpr std::uint8_t kFieldLength = 58, kReply = 0x80, kController = 0x06, kDisplay = 0x01, kKeyboard = 0x02;
  const Model5250& model = options_.model;
  Bytes out(kLength, 0);
  const auto put = [&out](std::size_t at, ByteView bytes) { std::ranges::copy(bytes, out.begin() + static_cast<std::ptrdiff_t>(at)); };
  put(2, Bytes{aid::kInboundField, 0, kFieldLength, kStructureClass, kQuery, kReply, kController, 0, 1, 3, 0});
  // The type has four characters, and the model has three.
  const CodePage& latin = *CodePage::find(37);
  const std::size_t dash = model.name.find('-');
  const std::string number(model.name.substr(dash + 1));
  out[29] = kDisplay;
  put(30, latin.encode(std::string(model.name.substr(0, dash))));
  put(34, latin.encode(std::string(3 - number.size(), '0') + number));
  out[37] = kKeyboard;
  put(44, Bytes{1, 0});  // 256 input fields.

  constexpr std::uint8_t kCustomization = 0xc0;
  // Row 1 column 1, Read MDT Alternate, the PA keys, Cursor Select, Move
  // Cursor, Transparent Data and Read Immediate Alternate.
  constexpr std::uint8_t kCommands = 0x7f;
  constexpr std::uint8_t kBothSizes = 0x30, kNormalOnly = 0x10, kPen = 0x08, kColor = 0x01;
  constexpr std::uint8_t kPrimary = 0x04, kSevenColors = 0x01;
  // A mouse, pictures, windows and controls, and errors in a window.
  constexpr std::uint8_t kEnhanced = 0x0f;
  constexpr std::uint8_t kWriteData = 0x80;
  out[46] = kCustomization;
  out[49] = kCommands;
  out[50] = static_cast<std::uint8_t>((model.wide ? kBothSizes : kNormalOnly) | kPen | (model.color ? kColor : 0));
  if (model.enhanced) {
    out[51] = static_cast<std::uint8_t>(kPrimary | (model.color ? kSevenColors : 0));
    out[53] = kEnhanced;
    out[54] = kWriteData;
  }
  if (options_.codepage->double_byte() != nullptr) {
    // Two-byte characters with Shift Out and Shift In, or with an extended
    // attribute. The codes do not need a field of their own.
    constexpr std::uint8_t kDoubleByte = 0x42;
    out[52] = kDoubleByte;
  }
  send(std::move(out));
}

}  // namespace openpcomm
