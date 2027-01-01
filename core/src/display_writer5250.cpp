// SPDX-License-Identifier: AGPL-3.0-only
#include "display_writer5250.h"

#include <algorithm>

#include "control5250.h"
#include "window5250.h"

namespace openpcomm {

using namespace ds5250;

namespace {

/// The structured fields for windows and controls.
enum StructuredField : std::uint8_t {
  kDefineSelection = 0x50,
  kCreateWindow = 0x51,
  kFreeCursor = 0x52,
  kDefineScrollBar = 0x53,
  kWriteData = 0x54,
  kProgramButtons = 0x55,
  kRemoveSelection = 0x58,
  kRemoveWindow = 0x59,
  kRemoveScrollBar = 0x5b,
  kRemoveAll = 0x5f,
};
constexpr std::uint8_t kStructureClass = 0xd9;

/// Return true if an extended attribute is correct for its plane.
constexpr bool is_extended(std::uint8_t plane, std::uint8_t attribute) {
  const std::uint8_t last = plane == kPrimaryPlane ? 0x9f : plane == kIdeographicPlane ? kDoubleByteStart : 0xbf;
  return attribute == 0 || (attribute >= 0x80 && attribute <= last);
}

}  // namespace

void DisplayWriter5250::write(Reader5250& in) {
  while (!in.at_end() && !in.next_is(kEscape)) {
    const std::uint8_t code = in.byte();
    if (code >= kNormal) {
      put(code);  // Most codes are characters.
    } else {
      order(code, in);
    }
  }
}

void DisplayWriter5250::order(std::uint8_t code, Reader5250& in) {
  switch (code) {
    case kSetAddress: set_address(in); break;
    case kInsertCursor:
      screen_.set_home(read_position(in, screen_.screen_size()));
      cursor_order_ = CursorOrder::Insert;
      break;
    case kMoveCursor:
      screen_.set_cursor(read_position(in, screen_.screen_size()));
      cursor_order_ = CursorOrder::Move;
      break;
    case kRepeatToAddress: repeat_to_address(in); break;
    case kEraseToAddress: erase_to_address(in); break;
    case kStartOfHeader: start_header(in); break;
    case kTransparentData:
      for (const std::uint8_t byte : in.take(static_cast<std::size_t>(in.number16()))) {
        put(byte);
      }
      break;
    case kWriteExtended: write_extended(in); break;
    case kStartOfField: start_field(in); break;
    case kDisplayField: structured_field(in.structured_field()); break;
    // A display keeps each code that is not an order, and shows a blank.
    // Some hosts send such codes in their text.
    default: put(code);
  }
}

/// Write one character at the display address.
void DisplayWriter5250::put(std::uint8_t code) {
  require(address_ >= 0, sense::kBadAddress);
  require(address_ < screen_.size(), sense::kDataPastEnd);
  screen_.put_code(address_++, code);
}

void DisplayWriter5250::set_address(Reader5250& in) {
  // Column 0 is correct only in the first row. It is for the attribute of a
  // field that starts at the first position.
  if (in.next_is(1)) {
    Reader5250 ahead = in;
    ahead.byte();
    if (ahead.next_is(0)) {
      in.take(2);
      address_ = -1;
      next_field_.reset();
      return;
    }
  }
  address_ = read_position(in, screen_.screen_size());
  next_field_.reset();
}

void DisplayWriter5250::start_header(Reader5250& in) {
  constexpr int kMaxLength = 7;
  constexpr std::size_t kFirstKeys = 5;
  constexpr std::size_t kLastKeys = 7;
  on_lock_();
  const int length = in.byte();
  require(length >= 1 && length <= kMaxLength, sense::kBadHeaderLength);
  const ByteView data = in.take(static_cast<std::size_t>(length));
  Header5250 header{optional_byte(data, 1), optional_byte(data, 3), optional_byte(data, 4), {}};
  // A header without all three bytes for the function keys selects no keys.
  for (std::size_t i = 0; i < header.command_keys.size() && data.size() >= kLastKeys; ++i) {
    header.command_keys[i] = optional_byte(data, kFirstKeys + i);
  }
  screen_.clear_format(header);
}

void DisplayWriter5250::repeat_to_address(Reader5250& in) {
  const int last = read_position(in, screen_.screen_size());
  const std::uint8_t code = in.byte();
  require(last >= address_, sense::kAddressBefore);
  while (address_ <= last) {
    put(code);
  }
  next_field_.reset();
}

void DisplayWriter5250::erase_to_address(Reader5250& in) {
  constexpr int kMinLength = 2, kMaxLength = 5;
  const int last = read_position(in, screen_.screen_size());
  const int length = in.byte();
  require(length >= kMinLength && length <= kMaxLength, sense::kBadExtendedType);
  const ByteView planes = in.take(static_cast<std::size_t>(length - 1));
  require(last >= address_, sense::kAddressBefore);
  require(address_ >= 0, sense::kBadAddress);
  const bool has_double_byte = screen_.has_double_byte();
  for (const std::uint8_t plane : planes) {
    require(plane == kScreenPlane || plane == kPrimaryPlane || plane == kColorPlane ||
                (plane == kIdeographicPlane && has_double_byte) || plane == kAllPlanes,
            sense::kBadExtendedType);
  }
  for (; address_ <= last; ++address_) {
    Cell5250& cell = screen_.cell(address_);
    for (const std::uint8_t plane : planes) {
      if (plane == kScreenPlane || plane == kAllPlanes) {
        screen_.put_code(address_, 0);
      }
      if (plane == kPrimaryPlane || plane == kAllPlanes) {
        cell.primary = 0;
      }
      if (plane == kColorPlane || plane == kAllPlanes) {
        cell.color = 0;
      }
      if (plane == kIdeographicPlane || plane == kAllPlanes) {
        cell.double_byte = 0;
      }
    }
  }
  next_field_.reset();
}

void DisplayWriter5250::write_extended(Reader5250& in) {
  const std::uint8_t plane = in.byte(), attribute = in.byte();
  require(plane == kPrimaryPlane || plane == kColorPlane || (plane == kIdeographicPlane && screen_.has_double_byte()),
          sense::kBadExtendedType);
  require(is_extended(plane, attribute), sense::kBadExtendedAttribute);
  require(address_ >= 0 && address_ < screen_.size(), sense::kBadAddress);
  Cell5250& cell = screen_.cell(address_);
  (plane == kPrimaryPlane ? cell.primary : plane == kColorPlane ? cell.color : cell.double_byte) = attribute;
}

// ---------------------------------------------------------------------------
// Fields

void DisplayWriter5250::start_field(Reader5250& in) {
  constexpr std::uint8_t kWordMask = 0xc0, kFormatWord = 0x40, kControlWord = 0x80;
  const int attribute_at = next_field_.value_or(address_);
  InputField5250 field;
  field.start = attribute_at + 1;
  require(!in.at_end(), sense::kDataEnded);
  const bool input = (in.peek() & kWordMask) == kFormatWord;
  if (input) {
    field.format = static_cast<std::uint16_t>(in.number16());
    while (!in.at_end() && (in.peek() & kWordMask) == kControlWord) {
      field.controls.push_back(static_cast<std::uint16_t>(in.number16()));
    }
  }
  field.attribute = in.byte();
  require(is_attribute(field.attribute), sense::kBadAttribute);
  field.length = in.number16();
  require(attribute_at < screen_.size(), sense::kBadInputAddress);
  const bool is_new = !input || screen_.find_field_start(field.start) < 0;
  if (input) {
    on_lock_();
    add_input_field(field);
  } else {
    require(field.end() <= screen_.size(), sense::kFieldPastEnd);
  }
  if (attribute_at >= 0) {
    screen_.put_code(attribute_at, field.attribute);
  }
  // An attribute after the field stops the effect of the first one.
  if (is_new && field.length > 0 && field.end() < screen_.size() && !screen_.on_window_border(field.end())) {
    screen_.put_code(field.end(), kNormal);
  }
  if (input && is_new) {
    screen_.start_double_byte(screen_.find_field_start(field.start));
  }
  address_ = field.start;
  next_field_ = field.end();
}

/// Add a field to the format table, or change the field that is there.
void DisplayWriter5250::add_input_field(InputField5250 field) {
  if (const int index = screen_.find_field_start(field.start); index >= 0) {
    InputField5250& old = screen_.fields()[index];
    const std::uint16_t format = old.segment() == Segment5250::Middle || old.segment() == Segment5250::Last
                                     ? screen_.fields()[screen_.first_segment(index)].format
                                     : field.format;
    old.format = format;
    old.attribute = field.attribute;
    return;
  }
  check_field(field);
  const bool modified = field.modified();
  const Segment5250 segment = field.segment();
  const auto index = screen_.add_field(std::move(field));
  require(index.has_value(), sense::kTableFull);
  if (segment == Segment5250::Middle || segment == Segment5250::Last) {
    // All parts use the format of the first part.
    auto& fields = screen_.fields();
    const InputField5250& first = fields[screen_.first_segment(*index)];
    const bool changed = first.modified() || modified;
    fields[*index].format = first.format;
    screen_.mark_field(*index, changed);
  }
}

/// Stop if a new input field does not agree with the rules.
void DisplayWriter5250::check_field(const InputField5250& field) const {
  constexpr std::uint8_t kModulus10 = 0xa0, kModulus11 = 0x40;
  constexpr int kMaxSelfCheck = 33;
  require(field.length >= (field.is_signed() ? 2 : 1), sense::kBadInputLength);
  require(field.end() <= screen_.size(), sense::kFieldPastEnd);
  const auto check = field.control_word(fcw::kSelfCheck);
  if (check) {
    require(*check == kModulus10 || *check == kModulus11, sense::kBadSelfCheck);
    require(field.length <= kMaxSelfCheck, sense::kSelfCheckTooLong);
  }
  if (field.word_wrap()) {
    const Shift5250 shift = field.shift();
    require(!field.is_signed() && shift != Shift5250::NumericOnly && shift != Shift5250::DigitsOnly &&
                field.adjust() == Adjust5250::None && !field.has(ffw::kDuplicate) && !field.control_word(fcw::kPen) &&
                !check,
            sense::kBadWordWrap);
  }
  const auto word = std::ranges::find_if(field.controls, [](std::uint16_t control) {
    return control >> 8 == fcw::kContinued && (control & 0xff) != fcw::kWordWrap;
  });
  if (word != field.controls.end()) {
    require((*word & 0xff) >= 1 && (*word & 0xff) <= 3, sense::kBadSegment);
    check_segment(field, field.segment());
  }
}

/// Stop if a part of a continued field does not agree with the rules.
void DisplayWriter5250::check_segment(const InputField5250& field, Segment5250 segment) const {
  require(screen_.header().first_field == 0 && field.start / screen_.columns() == (field.end() - 1) / screen_.columns(),
          sense::kBadSegment);
  if (segment == Segment5250::First) {
    require(!field.control_word(fcw::kSelfCheck) && !field.control_word(fcw::kPen) && !field.input_output() &&
                !field.right_adjust() && field.adjust() != Adjust5250::MandatoryFill,
            sense::kBadSegment);
    return;
  }
  // The field before this one must be an open continued field.
  const auto& fields = screen_.fields();
  const auto after = std::ranges::upper_bound(fields, field.start, {}, &InputField5250::start);
  const Segment5250 before = after == fields.begin() ? Segment5250::None : std::prev(after)->segment();
  require(before == Segment5250::First || before == Segment5250::Middle, sense::kBadSegment);
}

// ---------------------------------------------------------------------------
// Structured fields

void DisplayWriter5250::structured_field(ByteView field) {
  require(field[2] == kStructureClass, sense::kBadFieldType);
  auto& windows = screen_.windows();
  switch (field[3]) {
    case kDefineSelection: {
      on_lock_();
      if (SelectionField5250::is_for_mouse(field)) {
        const auto selection = std::make_shared<SelectionField5250>();
        define_control(screen_, address_, field, selection);
        screen_.header().flags |= selection->input_only_cursor() ? Header5250::kInputOnlyCursor : 0;
      }
      break;
    }
    case kDefineScrollBar:
      on_lock_();
      define_control(screen_, address_, field, std::make_shared<ScrollBar5250>());
      break;
    case kCreateWindow: create_window(screen_, address_, field); break;
    case kRemoveWindow: remove_window(screen_, address_, field); break;
    case kFreeCursor:
      if (!windows.empty()) {
        windows.back().restrict_cursor = false;
      }
      break;
    case kRemoveAll: windows.clear(); break;
    case kWriteData: write_data(field); break;
    case kProgramButtons: program_buttons(field); break;
    // The controls here are characters. The host removes them with the next
    // format table.
    case kRemoveSelection:
    case kRemoveScrollBar: break;
    default: throw DataStreamError{sense::kBadFieldType};
  }
}

void DisplayWriter5250::write_data(ByteView field) {
  constexpr std::uint8_t kToField = 0x80;
  constexpr std::size_t kDataStart = 6;
  require(field.size() > kDataStart, sense::kBadFieldLength);
  require(field[4] & kToField, sense::kBadFieldParameter);
  const int index = screen_.find_field_start(address_);
  require(index >= 0 && screen_.first_segment(index) == index && !screen_.fields()[index].control,
          sense::kWriteOutsideField);
  require(screen_.write_field(index, field.subspan(kDataStart)), sense::kWriteTooLong);
}

void DisplayWriter5250::program_buttons(ByteView field) {
  constexpr std::size_t kMajorLength = 7, kEntryLength = 4;
  constexpr int kLastEvent = 0x12;
  require(field.size() >= kMajorLength && (field.size() - kMajorLength) % kEntryLength == 0, sense::kBadFieldLength);
  buttons_.clear();
  for (std::size_t at = kMajorLength; at < field.size(); at += kEntryLength) {
    const MouseButton5250 button{field[at], field[at + 1], field[at + 2], field[at + 3]};
    const auto correct = [](int event) { return event >= 1 && event <= kLastEvent; };
    if (correct(button.first) && (!button.two_events() || correct(button.second))) {
      std::erase_if(buttons_, [&](const MouseButton5250& old) { return old.first == button.first; });
      buttons_.push_back(button);
    }
  }
}

}  // namespace openpcomm
