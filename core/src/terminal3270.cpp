// SPDX-License-Identifier: AGPL-3.0-only
// The formats of the structured fields and of the query replies are in the
// 3270 Data Stream Programmer's Reference (GA23-0059), chapters 5 and 6.
#include "openpcomm/terminal3270.h"

#include <algorithm>
#include <utility>

#include "ds3270.h"

namespace openpcomm {

using namespace ds3270;

namespace {

constexpr std::uint8_t kInbound3270 = 0x80;
constexpr int kMaxSize = 16383;
constexpr int kMaxPartitions = 16;

// The size of one character of a 3279 terminal, in points, and the distance
// between the points, in millimeters as a fraction.
constexpr int kCellWidth = 9, kCellHeight = 12;
constexpr std::uint8_t kPointDistance[] = {0x00, 0x0a, 0x02, 0xe5, 0x00, 0x02, 0x00, 0x6f};
// The same for a 3179 G terminal, which has graphics.
constexpr int kGraphicCellHeight = LoadedSymbol::kHeight;
constexpr std::uint8_t kGraphicPointDistance[] = {0x00, 0x01, 0x00, 0x03, 0x00, 0x04, 0x00, 0x09};

/// Return the AID of a key, or 0 if the key does not send data.
std::uint8_t aid_of(Key key) {
  static constexpr std::uint8_t kFunctionKeys[] = {0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
                                                   0xf9, 0x7a, 0x7b, 0x7c, 0xc1, 0xc2, 0xc3, 0xc4,
                                                   0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0x4a, 0x4b, 0x4c};
  if (key >= Key::Pf1 && key <= Key::Pf24) {
    return kFunctionKeys[static_cast<int>(key) - static_cast<int>(Key::Pf1)];
  }
  switch (key) {
    case Key::Enter: return kEnter;
    case Key::Pa1: return 0x6c;
    case Key::Pa2: return 0x6e;
    case Key::Pa3: return 0x6b;
    default: return 0;
  }
}

/// Return true for an AID that sends no cursor address and no fields.
bool is_short_read(std::uint8_t aid) {
  return aid == 0x6c || aid == 0x6e || aid == 0x6b || aid == kClear;
}

/// Return true if the user must press Reset before the next key.
bool is_operator_error(Inhibit inhibit) {
  return inhibit == Inhibit::ProtectedField || inhibit == Inhibit::NumericOnly ||
         inhibit == Inhibit::FieldFull || inhibit == Inhibit::WrongSet || inhibit == Inhibit::NotSupported;
}

/// Read an optional 16-bit number of a structured field.
/// @param data      The structured field data.
/// @param at        The position of the number.
/// @param fallback  The value if the field ends before the number.
int optional16(ByteView data, std::size_t at, int fallback) {
  return at + 1 < data.size() ? read16(data, at) : fallback;
}

/// Return true if the 3270 addresses can reach all positions of a size.
bool is_valid(ScreenSize size) {
  return size.rows > 0 && size.columns > 0 && size.columns <= kMaxSize / size.rows;
}

}  // namespace

ScreenSize model_size(int model) {
  switch (model) {
    case 3: return {32, 80};
    case 4: return {43, 80};
    case 5: return {27, 132};
    default: return {24, 80};
  }
}

Terminal3270::Terminal3270(Options options)
    : Screen(24, 80), options_(options), aid_(kNoAid) {
  if (!is_valid(options_.alternate)) {
    options_.alternate = {};
  }
  reset();
}

void Terminal3270::reset() {
  normal_ = {};
  alternate_ = options_.alternate;
  aid_ = kNoAid;
  insert_mode_ = alarm_ = print_ = text_mode_ = false;
  output_.clear();
  symbols_->clear();
  use_one_partition();
}

void Terminal3270::set_sizes(ScreenSize normal, ScreenSize alternate) {
  const ScreenSize limit = options_.alternate;
  const auto fits = [&](ScreenSize size) {
    return size.rows > 0 && size.columns > 0 && size.rows <= std::max(limit.rows, 24) &&
           size.columns <= std::max(limit.columns, 80);
  };
  normal_ = fits(normal) ? normal : ScreenSize{};
  alternate_ = fits(alternate) ? alternate : limit;
  use_one_partition();
}

// ---------------------------------------------------------------------------
// Partitions

/// Make a screen that shows the symbols of the host.
std::unique_ptr<Screen3270> Terminal3270::make_screen(ScreenSize size) const {
  auto out = std::make_unique<Screen3270>(size.rows, size.columns, *options_.codepage);
  if (options_.graphics) {
    out->use_symbols(symbols_.get());
  }
  return out;
}

/// Remove all partitions and make the screen that the terminal has without
/// partition commands.
void Terminal3270::use_one_partition() {
  partitions_.clear();
  explicit_ = false;
  active_id_ = 0;
  Partition partition;
  partition.screen = make_screen(normal_);
  partitions_.emplace(0, std::move(partition));
  set_size(normal_.rows, normal_.columns);
}

Terminal3270::Partition* Terminal3270::find_partition(int pid) {
  const auto found = partitions_.find(pid);
  return found == partitions_.end() ? nullptr : &found->second;
}

/// Give the cursor to a partition.
void Terminal3270::activate(int pid) {
  active_id_ = pid;
  update_cursor();
}

/// Copy the cursor of the active partition to the display. Move the window
/// if the cursor is not in it.
void Terminal3270::update_cursor() {
  Partition& partition = active();
  const int cursor = partition.screen->cursor();
  if (!explicit_) {
    set_cursor(cursor);
    return;
  }
  const int row = cursor / partition.screen->columns();
  const int column = cursor % partition.screen->columns();
  partition.first_row = std::clamp(partition.first_row, row - partition.view_rows + 1, row);
  partition.first_column = std::clamp(partition.first_column, column - partition.view_columns + 1, column);
  set_cursor((partition.view_row + row - partition.first_row) * columns() + partition.view_column + column -
             partition.first_column);
}

void Terminal3270::render(std::span<DisplayCell> cells) const {
  if (!explicit_) {
    active().screen->render(cells);
    return;
  }
  std::ranges::fill(cells, DisplayCell{});
  for (const auto& [pid, partition] : partitions_) {
    const Screen3270& screen = *partition.screen;
    std::vector<DisplayCell> content(screen.size());
    screen.render(content);
    for (int row = 0; row < partition.view_rows; ++row) {
      const auto from = content.begin() + (partition.first_row + row) * screen.columns() + partition.first_column;
      std::copy_n(from, partition.view_columns,
                  cells.begin() + (partition.view_row + row) * columns() + partition.view_column);
    }
  }
}

CellPicture Terminal3270::picture(int position) const {
  if (!explicit_) {
    return active().screen->picture(position);
  }
  const int row = position / columns(), column = position % columns();
  CellPicture out;
  // The last partition at the position is the one that render() shows.
  for (const auto& [pid, partition] : partitions_) {
    const Block window{partition.view_row, partition.view_column, partition.view_rows, partition.view_columns};
    if (window.contains(row, column)) {
      out = partition.screen->picture((partition.first_row + row - window.row) * partition.screen->columns() +
                                      partition.first_column + column - window.column);
    }
  }
  return out;
}

/// Do Create Partition.
/// @param data  The data, from the partition number.
CommandResult Terminal3270::create_partition(ByteView data) {
  if (data.empty() || data[0] > 0x7e || partitions_.size() > kMaxPartitions) {
    return CommandResult::BadCommand;
  }
  const ScreenSize display = options_.alternate;
  const int pid = data[0];
  const bool wide = data.size() > 1 && (data[1] & 0x0f) == 1;
  const ScreenSize size = {optional16(data, 3, display.rows), optional16(data, 5, display.columns)};
  Partition partition;
  partition.view_row = optional16(data, 7, 0);
  partition.view_column = optional16(data, 9, 0);
  partition.view_rows = optional16(data, 11, std::min(size.rows, display.rows));
  partition.view_columns = optional16(data, 13, std::min(size.columns, display.columns));
  partition.first_row = optional16(data, 15, 0);
  partition.first_column = optional16(data, 17, 0);
  const bool valid = is_valid(size) && partition.view_rows > 0 && partition.view_columns > 0 &&
                     partition.view_row + partition.view_rows <= display.rows &&
                     partition.view_column + partition.view_columns <= display.columns &&
                     partition.first_row + partition.view_rows <= size.rows &&
                     partition.first_column + partition.view_columns <= size.columns;
  if (!valid) {
    return CommandResult::BadCommand;
  }
  partition.screen = make_screen(size);
  partition.screen->set_wide_addresses(wide);
  if (!explicit_) {
    // The first partition replaces the usual screen.
    partitions_.clear();
    explicit_ = true;
    set_size(display.rows, display.columns);
    active_id_ = pid;
  }
  partitions_.insert_or_assign(pid, std::move(partition));
  update_cursor();
  return CommandResult::Done;
}

// ---------------------------------------------------------------------------
// Commands from the host

CommandResult Terminal3270::receive(ByteView record) {
  if (record.empty()) {
    return CommandResult::BadCommand;
  }
  text_mode_ = false;
  const std::uint8_t command = normalize(record[0]);
  const ByteView data = record.subspan(1);
  // A reply to the last key shows that the host works. Only the Write
  // Control Character unlocks the keyboard.
  if (inhibit_ == Inhibit::Wait || inhibit_ == Inhibit::NotConnected) {
    inhibit_ = Inhibit::System;
  }
  switch (command) {
    case kEraseWrite:
    case kEraseWriteAlternate:
      if (explicit_) {
        use_one_partition();
      }
      [[fallthrough]];
    case kWrite:
    case kEraseAllUnprotected: return write(active(), command, data);
    case kReadBuffer:
    case kReadModified:
    case kReadModifiedAll: return read(active(), active_id_, command, aid_);
    case kWriteStructuredField: {
      devices_.start_message();
      const CommandResult result = structured_fields(data);
      devices_.end_message();
      return result;
    }
    case kNoOperation: return CommandResult::Done;
    default: return CommandResult::BadCommand;
  }
}

/// Clear a partition.
/// @param partition  The partition.
/// @param alternate  True for the alternate size. A partition that the host
///                   made keeps its size.
void Terminal3270::erase(Partition& partition, bool alternate) {
  if (explicit_) {
    partition.screen->erase(partition.screen->rows(), partition.screen->columns());
  } else {
    const ScreenSize size = alternate ? alternate_ : normal_;
    partition.screen->erase(size.rows, size.columns);
    set_size(size.rows, size.columns);
  }
}

/// Do a command that writes.
/// @param partition  The partition to change.
/// @param command    The SNA code of the command.
/// @param data       The data, from the Write Control Character.
CommandResult Terminal3270::write(Partition& partition, std::uint8_t command, ByteView data) {
  CommandResult result = CommandResult::Done;
  WriteActions actions;
  if (command == kEraseAllUnprotected) {
    partition.screen->erase_all_unprotected();
    actions.restore_keyboard = true;
  } else {
    const bool erased = command != kWrite;
    if (erased) {
      erase(partition, command == kEraseWriteAlternate);
    }
    result = partition.screen->write(data, erased, actions);
  }
  if (actions.restore_keyboard) {
    aid_ = kNoAid;
    inhibit_ = Inhibit::None;
    insert_mode_ = false;
  }
  alarm_ = alarm_ || actions.sound_alarm;
  print_ = print_ || actions.start_printer;
  update_cursor();
  if (transfer_ != nullptr && actions.restore_keyboard && !explicit_) {
    if (const auto answer = transfer_->receive_screen(*partition.screen)) {
      key(*answer);
    }
  }
  return result;
}

/// Do a command that reads.
/// @param partition  The partition to read.
/// @param pid        The number of the partition.
/// @param command    The SNA code of the command.
/// @param aid        The attention identifier to send.
CommandResult Terminal3270::read(const Partition& partition, int pid, std::uint8_t command, std::uint8_t aid) {
  if (aid == kStructuredField && command != kReadBuffer) {
    output_.push_back(transfer_reply_);
    return CommandResult::Replied;
  }
  Bytes reply{aid};
  if (aid == kTestRequest && command != kReadBuffer) {
    // The Test Request key sends the header SOH % / STX and no cursor address.
    // Read Buffer has the usual AID and cursor address also after this key.
    reply = {0x01, 0x6c, 0x61, 0x02};
    append(reply, partition.screen->read_modified());
    send_inbound(pid, reply);
    return CommandResult::Replied;
  }
  if (command == kReadModified && is_short_read(aid)) {
    send_inbound(pid, reply);
    return CommandResult::Replied;
  }
  append(reply, partition.screen->cursor_address());
  append(reply, command == kReadBuffer
                    ? partition.screen->read_buffer()
                    : partition.screen->read_modified(command == kReadModifiedAll || aid != kSelectorPen));
  send_inbound(pid, reply);
  return CommandResult::Replied;
}

/// Put a record in the output. Data of a partition that the host made goes
/// into an Inbound 3270DS structured field.
/// @param pid   The number of the partition.
/// @param data  The record, from the AID.
void Terminal3270::send_inbound(int pid, const Bytes& data) {
  if (!explicit_) {
    output_.push_back(data);
    return;
  }
  Bytes record{kStructuredField};
  append16(record, static_cast<int>(data.size()) + 4);
  record.push_back(kInbound3270);
  record.push_back(static_cast<std::uint8_t>(pid));
  append(record, data);
  output_.push_back(std::move(record));
}

std::optional<Bytes> Terminal3270::take_output() {
  if (output_.empty()) {
    return std::nullopt;
  }
  Bytes record = std::move(output_.front());
  output_.erase(output_.begin());
  return record;
}

// ---------------------------------------------------------------------------
// Structured fields

/// Do one structured field.
/// @param id    The type of the field.
/// @param data  The data after the type.
CommandResult Terminal3270::structured_field(std::uint8_t id, ByteView data) {
  const auto taken = transfer_ != nullptr && id == kDataTransfer ? std::optional(false) : devices_.receive(id, data);
  if (taken != std::optional(false)) {
    return taken ? CommandResult::Done : CommandResult::BadCommand;
  }
  switch (id) {
    case kReadPartitionField: return read_partition(data);
    case kEraseReset:
      if (data.empty() || (data[0] & 0x7f) != 0) {
        return CommandResult::BadCommand;
      }
      use_one_partition();
      erase(active(), data[0] == 0x80);
      return CommandResult::Done;
    case kSetReplyMode: return set_reply_mode(data);
    case kCreatePartition: return create_partition(data);
    case kOutbound3270: return outbound_3270(data);
    case kDataTransfer: receive_transfer(data); return CommandResult::Done;
    case kLoadSymbols: return options_.graphics ? symbols_->load(data) : CommandResult::BadCommand;
    case kLongId: return graphics_field(data);
    default: break;
  }
  // The other fields start with the number of a partition.
  Partition* partition = data.empty() ? nullptr : find_partition(data[0]);
  if (partition == nullptr) {
    return CommandResult::BadCommand;
  }
  switch (id) {
    case kResetPartition:
      partition->screen->set_reply_mode(ReplyMode::Field);
      return CommandResult::Done;
    case kSetWindowOrigin: {
      if (data.size() < 5 || !explicit_) {
        return CommandResult::BadCommand;
      }
      partition->first_row =
          std::min(read16(data, 1), partition->screen->rows() - partition->view_rows);
      partition->first_column =
          std::min(read16(data, 3), partition->screen->columns() - partition->view_columns);
      update_cursor();
      return CommandResult::Done;
    }
    case kActivatePartition: activate(data[0]); return CommandResult::Done;
    case kDestroyPartition:
      partitions_.erase(data[0]);
      if (partitions_.empty()) {
        use_one_partition();
      } else if (active_id_ == data[0]) {
        activate(partitions_.begin()->first);
      }
      return CommandResult::Done;
    default: return CommandResult::BadCommand;
  }
}

void Terminal3270::set_transfer(ScreenTransfer* transfer) {
  transfer_ = transfer;
  if (transfer_ != nullptr) {
    transfer_size_ = transfer_->packet_size();
  }
}

/// Do a field of a file transfer. The host can read the reply again with
/// Read Modified.
/// @param data  The data after the type of the field.
void Terminal3270::receive_transfer(ByteView data) {
  send_structured(transfer_ != nullptr ? transfer_->receive_field(data) : IndFileTransfer::refuse_field(data));
}

void Terminal3270::send_fields(int id, ByteView fields) { send_structured(AuxiliaryDevices::make_record(id, fields)); }

/// Send structured fields and keep them for Read Modified.
void Terminal3270::send_structured(Bytes record) {
  if (!record.empty()) {
    aid_ = kStructuredField;
    transfer_reply_ = record;
    output_.push_back(std::move(record));
  }
}

/// Do a field with graphics.
/// @param data  The second byte of the type, the partition number and the data.
CommandResult Terminal3270::graphics_field(ByteView data) {
  using Type = Graphics3270::FieldType;
  Partition* partition = data.size() < 2 ? nullptr : find_partition(data[1]);
  const Type type = data.empty() ? Type{} : static_cast<Type>(data[0]);
  if (partition == nullptr || !options_.graphics ||
      (type != Type::Data && type != Type::Picture && type != Type::Control)) {
    return CommandResult::BadCommand;
  }
  return partition->screen->graphics().receive(type, data.subspan(2));
}

/// Do Set Reply Mode.
/// @param data  The partition number, the mode and the attribute types.
CommandResult Terminal3270::set_reply_mode(ByteView data) {
  Partition* partition = data.size() < 2 ? nullptr : find_partition(data[0]);
  if (partition == nullptr || data[1] > static_cast<std::uint8_t>(ReplyMode::Character)) {
    return CommandResult::BadCommand;
  }
  const ByteView types = data.subspan(2);
  partition->screen->set_reply_mode(static_cast<ReplyMode>(data[1]), Bytes(types.begin(), types.end()));
  return CommandResult::Done;
}

/// Do Outbound 3270DS: a write command for one partition.
/// @param data  The partition number, the command and its data.
CommandResult Terminal3270::outbound_3270(ByteView data) {
  Partition* partition = data.size() < 2 ? nullptr : find_partition(data[0]);
  if (partition == nullptr) {
    return CommandResult::BadCommand;
  }
  const std::uint8_t command = data[1];
  switch (command) {
    case kWrite:
    case kEraseWrite:
    case kEraseWriteAlternate:
    case kEraseAllUnprotected: return write(*partition, command, data.subspan(2));
    default: return CommandResult::BadCommand;
  }
}

/// Do Read Partition: a query, or a read command for one partition.
/// @param data  The partition number, the type and its data.
CommandResult Terminal3270::read_partition(ByteView data) {
  if (data.size() < 2) {
    return CommandResult::BadCommand;
  }
  if (const auto result = answer_query(data)) {
    return *result;
  }
  const int pid = data[0];
  const std::uint8_t type = data[1];
  const Partition* partition = find_partition(pid);
  if (partition == nullptr || (type != kReadBuffer && type != kReadModified && type != kReadModifiedAll)) {
    return CommandResult::BadCommand;
  }
  return read(*partition, pid, type, kReadPartition);
}

Bytes Terminal3270::query_codes() const {
  Bytes out{kSummary, kUsableArea, kAlphanumericPartitions, kCharacterSets};
  if (options_.extended) {
    append(out, Bytes{kColor, kHighlighting});
  }
  append(out, Bytes{kReplyModes});
  if (options_.codepage->double_byte() != nullptr) {
    out.push_back(kDoubleByteAsia);
  }
  append(out, Bytes{kDataManagement, kImplicitPartition});
  if (options_.graphics) {
    append(out, Bytes{kTransparencyValues, kSegment, kProcedure, kLineTypes, kGraphicColor, kGraphicSymbolSets});
  }
  return out;
}

void Terminal3270::send_query_reply(Bytes fields) {
  fields.insert(fields.begin(), kStructuredField);
  output_.push_back(std::move(fields));
}

/// Add the data of one query reply.
/// @param out   The reply, which has the type already.
/// @param code  The type.
void Terminal3270::append_query_reply(Bytes& out, std::uint8_t code) const {
  const ScreenSize size = options_.alternate;
  const int cell_height = options_.graphics ? kGraphicCellHeight : kCellHeight;
  const auto add = [&](std::initializer_list<std::uint8_t> bytes) { out.insert(out.end(), bytes); };
  switch (code) {
    case kUsableArea:
      add({0x01, 0x00});  // 12-bit and 14-bit addresses. No special features.
      append16(out, size.columns);
      append16(out, size.rows);
      add({0x01});  // The distances are in millimeters.
      append(out, options_.graphics ? kGraphicPointDistance : kPointDistance);
      add({kCellWidth, static_cast<std::uint8_t>(cell_height)});
      append16(out, size.rows * size.columns);
      break;
    case kAlphanumericPartitions:
      // The number of partitions that the host can add, and the storage.
      add({static_cast<std::uint8_t>(options_.offer_partitions ? kMaxPartitions : 0)});
      append16(out, options_.offer_partitions ? kMaxSize : size.rows * size.columns);
      add({0x00});
      break;
    case kCharacterSets:
      append_character_sets(out, *options_.codepage, character_sets());
      break;
    case kDoubleByteAsia:
      // The host can send Shift Out and Shift In for the set X'80', and it can
      // permit the user to add them.
      add({0x00, 3, 0x01, 0x80, 3, 0x02, 0x01});
      break;
    case kColor:
      add({0x00, 16, 0x00, 0xf4});  // 16 colors. The default color is green.
      for (int color = 0xf1; color <= 0xff; ++color) {
        add({static_cast<std::uint8_t>(color), static_cast<std::uint8_t>(color)});
      }
      break;
    case kHighlighting:
      add({5, 0x00, 0xf0, kBlink, kBlink, kReverse, kReverse, kUnderscore, kUnderscore, kIntensify, kIntensify});
      break;
    case kReplyModes: add({0x00, 0x01, 0x02}); break;
    case kDataManagement:
      add({0x00, 0x00});
      append16(out, transfer_size_);
      append16(out, transfer_size_);
      add({0x01, 0x01});  // One file at a time, with the format of IND$FILE.
      break;
    case kImplicitPartition:
      add({0x00, 0x00, 0x0b, 0x01, 0x00});
      append16(out, 80);
      append16(out, 24);
      append16(out, size.columns);
      append16(out, size.rows);
      break;
    // The replies for graphics are the ones of a 3179 G terminal.
    case kTransparencyValues: add({2, 0x00, 0xf0, kOpaque, kOpaque}); break;
    case kSegment:
      // The orders of level 2. The terminal does not keep segments.
      add({0x00, 0x02, 0x00, 0x00, 0x00, 0xff, 0xff});
      add({5, 0x02, 0x00, 0x80, 0x00});  // It can paint behind a picture.
      add({5, 0x02, 0x04, 0x80, 0x00});  // It can draw the boundary of an area.
      break;
    case kProcedure:
      add({0x00, 0x01, 0x00, 0x00, 0x00, 0xff, 0xff, 0x06, 0x00, 0x06, 0x00});
      add({6, 0x01, 0xff, 0xff, 0xff, 0xf0});
      break;
    case kLineTypes:
      add({0x00, 9, 0, 7});
      for (std::uint8_t type = 1; type <= 8; ++type) {
        add({type, type});
      }
      break;
    case kGraphicColor:
      // Green on black, and 8 colors with one intensity.
      add({0x00, 0x04, 0x00, 0x01, 0xff, 0x00, 0x08, 0x00, 0x08});
      for (std::uint8_t color = 0; color < 8; ++color) {
        add({0x00, color, static_cast<std::uint8_t>(color >> 1 & 1), static_cast<std::uint8_t>(color & 1),
             static_cast<std::uint8_t>(color >> 2), 0x00});
      }
      break;
    case kGraphicSymbolSets: append_symbol_stores(out); break;
    default: break;
  }
}

/// Return the data of the query reply for the character sets.
StructuredFields::CharacterSets Terminal3270::character_sets() const {
  if (!options_.graphics) {
    return {0x82, 0, kCellWidth, kCellHeight, 0, {}};
  }
  // The host can load symbols with the usual size or a smaller one.
  CharacterSets out{0xf2, 0x40, kCellWidth, kGraphicCellHeight, SymbolSets::kFormats, {}};
  for (const SymbolSets::Store& store : symbols_->stores()) {
    if (!store.is_for_graphics) {
      out.more.push_back({store.number, static_cast<std::uint8_t>(store.has_colors ? 0xc0 : 0x80), store.id});
    }
  }
  return out;
}

/// Add the data of the query reply for the symbols in the graphics.
void Terminal3270::append_symbol_stores(Bytes& out) const {
  constexpr std::uint8_t kDefinition = 0x01, kFormatGroup = 2;
  const auto add = [&](std::initializer_list<std::uint8_t> bytes) { out.insert(out.end(), bytes); };
  add({0x70, 0x80, kCellWidth, kGraphicCellHeight, 0x01, 0x00, kFormatGroup});
  for (const std::uint32_t formats : {std::uint32_t{0}, SymbolSets::kFormats}) {
    append16(out, static_cast<int>(formats >> 16));
    append16(out, static_cast<int>(formats & 0xffff));
  }
  // The usual characters. The host cannot use them as a pattern.
  add({16, kDefinition, 0, 0x10, 0x00, 0x80, 0x80, 0, 0, kCellWidth, kGraphicCellHeight, 0});
  append16(out, static_cast<int>(options_.codepage->charset_id() >> 16));
  append16(out, static_cast<int>(options_.codepage->charset_id() & 0xffff));
  for (const SymbolSets::Store& store : symbols_->stores()) {
    add({11, kDefinition, store.number, static_cast<std::uint8_t>(store.has_colors ? 0xc0 : 0x80), store.id, 0, 0,
         kFormatGroup, kFormatGroup, kCellWidth, kGraphicCellHeight});
  }
}

// ---------------------------------------------------------------------------
// The keyboard

void Terminal3270::receive_text(ByteView text) {
  if (!text_mode_) {
    use_one_partition();
  }
  text_mode_ = true;
  active_screen().write_text(text);
  text_start_ = active_screen().cursor();
  inhibit_ = Inhibit::None;
  update_cursor();
}

/// Send a key to the host and lock the keyboard.
/// @param aid  The attention identifier of the key.
void Terminal3270::send_aid(std::uint8_t aid) {
  if (text_mode_) {
    if (aid == kEnter) {
      output_.push_back(active_screen().text_from(text_start_));
      inhibit_ = Inhibit::Wait;
    }
    return;
  }
  active_screen().straighten();
  insert_mode_ = false;
  inhibit_ = Inhibit::Wait;
  aid_ = aid;
  read(active(), active_id_, kReadModified, aid);
}

/// Do the Clear key.
void Terminal3270::clear_key() {
  if (explicit_) {
    erase(active(), false);
  } else {
    // The screen keeps its size.
    active_screen().erase(rows(), columns());
  }
  active_screen().erase_graphics();
  text_start_ = 0;
  send_aid(kClear);
}

/// Lock the keyboard if a key had an error.
void Terminal3270::use_edit_result(EditResult result) {
  switch (result) {
    case EditResult::Done: break;
    case EditResult::ProtectedField: inhibit_ = Inhibit::ProtectedField; break;
    case EditResult::NumericOnly: inhibit_ = Inhibit::NumericOnly; break;
    case EditResult::FieldFull: inhibit_ = Inhibit::FieldFull; break;
    case EditResult::WrongSet: inhibit_ = Inhibit::WrongSet; break;
  }
}

void Terminal3270::key(Key key) {
  if (key == Key::Reset) {
    if (is_operator_error(inhibit_) || inhibit_ == Inhibit::System) {
      inhibit_ = Inhibit::None;
    }
    insert_mode_ = false;
    return;
  }
  if (inhibit_ != Inhibit::None) {
    return;
  }
  Screen3270& screen = active_screen();
  if (const auto steps = screen.steps_of(key)) {
    screen.set_cursor(steps->position.value_or(screen.cursor()));
    for (int i = 0; i < steps->count; ++i) {
      this->key(steps->key);
    }
    update_cursor();
    return;
  }
  screen.set_insert_mode(insert_mode_);
  if (const std::uint8_t aid = aid_of(key); aid != 0) {
    send_aid(aid);
  } else {
    switch (key) {
      case Key::Clear: clear_key(); break;
      case Key::SysReq: send_aid(kTestRequest); break;
      case Key::Up: screen.move_cursor(-1, 0); break;
      case Key::Down: screen.move_cursor(1, 0); break;
      case Key::Left: screen.move_cursor(0, -1); break;
      case Key::Right: screen.move_cursor(0, 1); break;
      case Key::Home: screen.home(); break;
      case Key::Tab: screen.tab(); break;
      case Key::BackTab: screen.back_tab(); break;
      case Key::NewLine: screen.new_line(); break;
      case Key::Backspace: use_edit_result(screen.backspace()); break;
      case Key::Delete: use_edit_result(screen.delete_character()); break;
      case Key::Insert: insert_mode_ = !insert_mode_; break;
      case Key::EraseEndOfField: use_edit_result(screen.erase_to_end_of_field()); break;
      case Key::EraseInput: screen.erase_input(); break;
      case Key::Duplicate: {
        const EditResult result = screen.type(kDuplicate, true);
        use_edit_result(result);
        if (result == EditResult::Done) {
          screen.set_cursor(screen.previous(screen.cursor()));
          screen.tab();
        }
        break;
      }
      case Key::FieldMark: use_edit_result(screen.type(kFieldMark, true)); break;
      case Key::CursorSelect: {
        const auto aid = screen.select(screen.cursor());
        if (!aid) {
          inhibit_ = Inhibit::ProtectedField;
        } else if (*aid != 0) {
          send_aid(*aid);
        }
        break;
      }
      default: inhibit_ = Inhibit::NotSupported; break;
    }
  }
  update_cursor();
}

void Terminal3270::type(char32_t character) {
  if (inhibit_ != Inhibit::None) {
    return;
  }
  Screen3270& screen = active_screen();
  screen.set_insert_mode(insert_mode_);
  const bool numeric = (character >= U'0' && character <= U'9') || character == U'.' || character == U'-';
  const auto result = screen.type_character(character, *options_.codepage, numeric || !options_.numeric_lock);
  if (!result) {
    inhibit_ = Inhibit::NotSupported;
    return;
  }
  use_edit_result(*result);
  update_cursor();
}

void Terminal3270::point(int position) {
  position = wrap(position);
  if (!explicit_) {
    active_screen().set_cursor(position);
    active_screen().leave_second_byte();
    set_cursor(active_screen().cursor());
    return;
  }
  const int row = position / columns(), column = position % columns();
  for (auto& [pid, partition] : partitions_) {
    const int inner_row = row - partition.view_row, inner_column = column - partition.view_column;
    if (inner_row >= 0 && inner_row < partition.view_rows && inner_column >= 0 &&
        inner_column < partition.view_columns) {
      partition.screen->set_cursor((partition.first_row + inner_row) * partition.screen->columns() +
                                   partition.first_column + inner_column);
      partition.screen->leave_second_byte();
      activate(pid);
      return;
    }
  }
}

}  // namespace openpcomm
