// SPDX-License-Identifier: AGPL-3.0-only
// The behavior follows the 3270 Data Stream Programmer's Reference
// (GA23-0059), chapter 8.
#include "openpcomm/printer3270.h"

#include <algorithm>
#include <utility>

#include "ds3270.h"

namespace openpcomm {

using namespace ds3270;

namespace {

// The header before the structured fields of an LU 1 session, without the
// direction of the data in the fourth byte.
constexpr std::uint8_t kHeader[] = {0x06, 0x01, 0x00, 0x0b, 0x60, 0x00};
constexpr std::uint8_t kInbound = 0x80;

// The unit of the sizes in the query replies, and the size of a character.
constexpr std::uint8_t kUnits[] = {0x00, 0x00, 0x01, 0x00, 0x78, 0x00, 0x01, 0x00, 0x48};  // 1/120 and 1/72 inch.
constexpr std::uint8_t kCellWidth = 12, kCellHeight = 12;

/// Return the length of a print line from the Write Control Character.
int line_length_of(std::uint8_t control) {
  static constexpr int kLengths[] = {0, 40, 64, 80};
  return kLengths[control >> 4 & 3];
}

/// Return the style on paper for a cell of the buffer.
PrintStyle style_of(const DisplayCell& cell) {
  // The colors after the host colors tell only the type of the field.
  const int color = static_cast<int>(cell.foreground);
  return {cell.intense, cell.underline, cell.reverse, false,
          color < 16 ? print_color(static_cast<std::uint8_t>(0xf0 + color)) : 0};
}

}  // namespace

Printer3270::Printer3270(const Options& options)
    : options_(options),
      pages_(options_.print),
      scs_(pages_, *options_.codepage, options_.print),
      alternate_(options.alternate),
      buffer_(normal_.rows, normal_.columns, *options_.codepage) {}

void Printer3270::reset() {
  pages_.reset();
  scs_.reset();
  set_sizes({}, options_.alternate);
  in_file_ = false;
  jobs_.clear();
  replies_.clear();
}

void Printer3270::set_sizes(ScreenSize normal, ScreenSize alternate) {
  normal_ = normal;
  alternate_ = alternate;
  buffer_.erase(normal_.rows, normal_.columns);
  unprinted_ = false;
}

// ---------------------------------------------------------------------------
// The jobs

void Printer3270::end_job(bool force) {
  if (force || !in_file_) {
    finish_job();
  }
  in_file_ = in_file_ && !force;
}

/// Complete the job, and start the next one with the initial form.
void Printer3270::finish_job() {
  if (unprinted_) {
    print_buffer();
  }
  if (HostJob job = pages_.take(); !job.pages.empty() || !job.raw.empty()) {
    jobs_.push_back(std::move(job));
  }
  pages_.reset();
  scs_.reset();
}

std::optional<HostJob> Printer3270::take_job() {
  if (jobs_.empty()) {
    return std::nullopt;
  }
  HostJob out = std::move(jobs_.front());
  jobs_.pop_front();
  return out;
}

std::optional<Printer3270::Reply> Printer3270::take_reply() {
  if (replies_.empty()) {
    return std::nullopt;
  }
  Reply out = std::move(replies_.front());
  replies_.pop_front();
  return out;
}

// ---------------------------------------------------------------------------
// The commands

CommandResult Printer3270::receive_scs(ByteView record) {
  lu1_ = true;
  if (record.size() >= std::size(kHeader) && std::equal(std::begin(kHeader), std::end(kHeader), record.begin())) {
    return structured_fields(record.subspan(std::size(kHeader)));
  }
  scs_.receive(record);
  return CommandResult::Done;
}

CommandResult Printer3270::receive_3270(ByteView record) {
  lu1_ = false;
  if (record.empty()) {
    return CommandResult::BadCommand;
  }
  const std::uint8_t command = normalize(record[0]);
  switch (command) {
    case kWrite:
    case kEraseWrite:
    case kEraseWriteAlternate:
    case kEraseAllUnprotected: return write(command, record.subspan(1));
    case kWriteStructuredField: return structured_fields(record.subspan(1));
    case kNoOperation: return CommandResult::Done;
    default: return CommandResult::BadCommand;
  }
}

/// Change the buffer, and print it if the host asks for it.
/// @param command  The SNA code of the command.
/// @param data     The data, from the Write Control Character.
CommandResult Printer3270::write(std::uint8_t command, ByteView data) {
  if (command == kEraseAllUnprotected) {
    buffer_.erase_all_unprotected();
    return CommandResult::Done;
  }
  const bool erased = command != kWrite;
  if (erased) {
    const ScreenSize size = command == kEraseWrite ? normal_ : alternate_;
    buffer_.erase(size.rows, size.columns);
    buffer_.set_cursor(0);
  }
  if (!data.empty()) {
    line_length_ = line_length_of(data[0]);
  }
  WriteActions actions;
  if (const CommandResult result = buffer_.write(data, erased, actions); result != CommandResult::Done) {
    return result;
  }
  unprinted_ = data.size() > 1;
  if (actions.start_printer) {
    print_buffer();
  }
  return CommandResult::Done;
}

CommandResult Printer3270::structured_field(std::uint8_t id, ByteView data) {
  switch (id) {
    case kReadPartitionField: return answer_query(data).value_or(CommandResult::BadCommand);
    case kScsData:
      // A reserved byte is before the data.
      if (!data.empty()) {
        scs_.receive(data.subspan(1));
      }
      return CommandResult::Done;
    case kOutbound3270: return data.size() < 2 ? CommandResult::BadCommand : receive_3270(data.subspan(1));
    case kEraseReset:
      if (data.empty()) {
        return CommandResult::BadCommand;
      }
      set_sizes(normal_, alternate_);
      return CommandResult::Done;
    case kSetReplyMode: return CommandResult::Done;  // A printer does not send its buffer.
    case kLongId: {
      constexpr std::uint8_t kFlags = 0xc0, kBegin = 0x80, kEnd = 0x40;
      if (data.size() < 3 || data[0] != kBeginEndOfFile) {
        return CommandResult::BadCommand;
      }
      if (const int flags = data[2] & kFlags; flags == kBegin || flags == kEnd) {
        finish_job();
        in_file_ = flags == kBegin;
      }
      return CommandResult::Done;
    }
    default: return CommandResult::BadCommand;
  }
}

// ---------------------------------------------------------------------------
// The queries

void Printer3270::send_query_reply(Bytes fields) {
  Bytes header{kStructuredField};
  if (lu1_) {
    header.assign(std::begin(kHeader), std::end(kHeader));
    header[3] |= kInbound;
  }
  fields.insert(fields.begin(), header.begin(), header.end());
  replies_.push_back({lu1_, std::move(fields)});
}

Bytes Printer3270::query_codes() const {
  return lu1_ ? Bytes{kSummary, kUsableArea, kCharacterSets, kColor, kHighlighting, kFileLimits, kDeviceCharacteristics}
              : Bytes{kSummary,      kUsableArea, kCharacterSets, kColor,
                      kHighlighting, kReplyModes, kFileLimits,    kImplicitPartition};
}

void Printer3270::append_query_reply(Bytes& out, std::uint8_t code) const {
  const auto add = [&](std::initializer_list<std::uint8_t> bytes) { out.insert(out.end(), bytes); };
  switch (code) {
    case kUsableArea:
      // A printer. An LU 1 session has no buffer with addresses.
      add({static_cast<std::uint8_t>(lu1_ ? 0x1f : 0x11), 0x00});
      append16(out, lu1_ ? options_.print.columns : 0);
      append16(out, lu1_ ? options_.print.lines : 0);
      append(out, kUnits);
      add({kCellWidth, kCellHeight});
      append16(out, lu1_ ? 0 : alternate_.rows * alternate_.columns);
      break;
    case kCharacterSets:
      add({0x82, 0x00, kCellWidth, kCellHeight});
      append_character_sets(out, options_.codepage->charset_id());
      break;
    case kColor:
      add({0x00, 8, 0x00, 0xf7});  // The default color is black.
      for (std::uint8_t color = 0xf1; color <= 0xf7; ++color) {
        add({color, color});
      }
      break;
    case kHighlighting:
      add({5, 0x00, 0xf0, kBlink, 0xf0, kReverse, kReverse, kUnderscore, kUnderscore, kIntensify, kIntensify});
      break;
    case kReplyModes: add({0x00, 0x01, 0x02}); break;
    case kFileLimits: add({0x00}); break;
    case kDeviceCharacteristics: {
      const auto lines = static_cast<std::uint8_t>(options_.print.lines);
      // For each group: the length, the ID, and X'80' if the printer has the
      // function. Then the densities, each with the largest line or page.
      add({0x00, 0x0d, 0xff, 0x01, 0x80, 10, 132, 12, 158, 15, 198, 17, 225});
      add({0x00, 0x0d, 0xff, 0x02, 0x80, 36, lines, 18, lines, 12, lines, 9, lines});
      add({0x00, 0x05, 0xff, 0x03, 0x00, 0x00, 0x05, 0xff, 0x04, 0x00});
      break;
    }
    case kImplicitPartition:
      add({0x00, 0x00, 0x0b, 0x03, 0x00, 0x00, 0x00});
      append16(out, normal_.rows * normal_.columns);
      add({0x00, 0x00});
      append16(out, alternate_.rows * alternate_.columns);
      break;
    default: break;
  }
}

// ---------------------------------------------------------------------------
// The print of the buffer

/// Print the full buffer with the format of the last command.
void Printer3270::print_buffer() {
  std::vector<DisplayCell> cells(static_cast<std::size_t>(buffer_.size()));
  buffer_.render(cells);
  if (line_length_ > 0) {
    print_lines(cells, line_length_);
  } else {
    print_stream(cells);
  }
  pages_.style = {};
  unprinted_ = false;
}

/// Print the buffer as lines with the same length.
/// @param cells   The characters of the buffer.
/// @param length  The number of positions in one line.
void Printer3270::print_lines(std::span<const DisplayCell> cells, int length) {
  const auto is_hidden = [this](int position) {
    const auto attribute = buffer_.attribute_at(position);
    return attribute && attribute->is_hidden();
  };
  for (int start = 0; start < buffer_.size(); start += length) {
    const int end = std::min(start + length, buffer_.size());
    bool has_data = !options_.print.skip_null_lines;
    int last = start;  // The position after the last visible character.
    for (int at = start; at < end; ++at) {
      const std::uint8_t code = buffer_.code(at);
      const DisplayCell& cell = cells[static_cast<std::size_t>(at)];
      if (code == kFormFeed && (at == start || options_.print.form_feed_anywhere)) {
        pages_.form_feed();
        pages_.to_column(at - start + 1);
        if (options_.print.form_feed_uses_position) {
          pages_.put(U' ');
        }
        continue;
      }
      if (buffer_.is_attribute(at) || code == kNull || code == kFormFeed || is_hidden(at)) {
        continue;
      }
      has_data = true;
      pages_.style = style_of(cell);
      if (cell.character != U' ' || cell.underline || cell.reverse) {
        pages_.to_column(at - start + 1);
        pages_.put(cell.character);
        last = at + 1;
      }
    }
    if (has_data || last > start) {
      pages_.new_line();
    } else {
      pages_.carriage_return();
    }
  }
}

/// Print the buffer as a stream: the host sends the end of each line.
/// @param cells  The characters of the buffer.
void Printer3270::print_stream(std::span<const DisplayCell> cells) {
  int empty = 0;  // Empty positions that print only if data follows.
  const auto print_empty = [&] {
    for (; empty > 0; --empty) {
      pages_.put(U' ');
    }
  };
  // After a full line, a new line is usually not one more line.
  const auto end_full_line = [&] {
    if (options_.print.nulls_as_spaces) {
      print_empty();
    }
    empty = 0;
    if (pages_.line_full() && options_.print.new_line_at_end) {
      pages_.new_line();
    }
  };
  bool start_of_line = true;
  for (int at = 0; at < buffer_.size(); ++at) {
    const auto attribute = buffer_.attribute_at(at);
    const bool printable = !buffer_.is_attribute(at) && !(attribute && attribute->is_hidden());
    const std::uint8_t code = buffer_.code(at);
    const DisplayCell& cell = cells[static_cast<std::size_t>(at)];
    const bool at_start = std::exchange(start_of_line, false);
    pages_.style = {};
    if (code == kFormFeed && (at_start || options_.print.form_feed_anywhere)) {
      empty = options_.print.form_feed_uses_position ? 1 : 0;
      pages_.form_feed();
      continue;
    }
    if (!printable || code == kNull) {
      ++empty;
      continue;
    }
    switch (code) {
      case kNewLine:
        end_full_line();
        pages_.new_line();
        start_of_line = true;
        break;
      case kCarriageReturn:
        end_full_line();
        pages_.carriage_return();
        start_of_line = true;
        break;
      case kEndOfMedium: at = buffer_.size(); break;
      default:
        print_empty();
        pages_.style = style_of(cell);
        pages_.put(cell.character);
        break;
    }
  }
  if (pages_.column() != 1) {
    pages_.new_line();
  }
}

}  // namespace openpcomm
