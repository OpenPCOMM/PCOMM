// SPDX-License-Identifier: AGPL-3.0-only
// The behavior follows "Systems Network Architecture - Sessions Between
// Logical Units" (GC20-1868), part 2. A code with an error in its parameters
// gets a default, because the host cannot print a job again after an error.
#include "openpcomm/scs.h"

#include <algorithm>
#include <utility>

#include "ds3270.h"

namespace openpcomm {

namespace {

/// The control codes.
enum Code : std::uint8_t {
  kNul = 0x00,
  kSelect = 0x04,
  kHorizontalTab = 0x05,
  kRequiredNewLine = 0x06,
  kGraphicEscape = 0x08,
  kSuperscript = 0x09,
  kVerticalTab = 0x0b,
  kFormFeed = 0x0c,
  kCarriageReturn = 0x0d,
  kNewLine = 0x15,
  kBackspace = 0x16,
  kOperator = 0x17,
  kFileSeparator = 0x1c,
  kGroupSeparator = 0x1d,
  kRecordSeparator = 0x1e,
  kUnitSeparator = 0x1f,
  kWordUnderscore = 0x23,
  kLineFeed = 0x25,
  kSetAttribute = 0x28,
  kFormat = 0x2b,
  kIndexReturn = 0x33,
  kPosition = 0x34,
  kTransparent = 0x35,
  kNumericBackspace = 0x36,
  kSubscript = 0x38,
  kIndentTab = 0x39,
  kRequiredFormFeed = 0x3a,
  kSubstituteCode = 0x3f,
  kSpace = 0x40,
  kRequiredSpace = 0x41,
  kSyllableHyphen = 0xca,
  kExpandedSpace = 0xe1,
  kEightOnes = 0xff,
};

/// The groups of the format code X'2B'.
enum Group : std::uint8_t {
  kHorizontalFormat = 0xc1,
  kVerticalFormat = 0xc2,
  kStartOfFormat = 0xc3,
  kLineDensity = 0xc6,
  kErrorAction = 0xc8,
  kPageFormat = 0xd2,
};
constexpr std::uint8_t kPrintDensity = 0x29;  // A type of the group kPageFormat.

/// Return a parameter, or 0 if the host did not send it.
int parameter(ByteView data, std::size_t index) { return index < data.size() ? data[index] : 0; }

/// Return the parameters from an index to the end.
std::vector<int> parameters(ByteView data, std::size_t index) {
  return index < data.size() ? std::vector<int>(data.begin() + static_cast<std::ptrdiff_t>(index), data.end())
                             : std::vector<int>();
}

/// Return the channel for a select code, or 0.
int channel_of(std::uint8_t code) {
  if (code >= 0x81 && code <= 0x89) {
    return code - 0x80;
  }
  return code >= 0x7a && code <= 0x7c ? code - 0x70 : 0;
}

}  // namespace

std::uint32_t print_color(std::uint8_t code) {
  // White characters are black on paper, and the light colors are darker.
  static constexpr std::uint32_t kColors[] = {0x000000, 0x0000d0, 0xd00000, 0xd000d0, 0x008000, 0x008080,
                                              0xa08000, 0x000000, 0x000000, 0x000080, 0xe07000, 0x700090,
                                              0x50a050, 0x40a0a0, 0x808080, 0x000000};
  return code >= 0xf0 ? kColors[code - 0xf0] : 0;
}

void ScsReader::reset() {
  rest_.clear();
  apl_ = shifted_ = pairs_ = false;
  substitute_ = U'-';
}

void ScsReader::receive(ByteView data) {
  Bytes joined;
  if (!rest_.empty()) {
    joined.reserve(rest_.size() + data.size());
    append(joined, rest_);
    append(joined, data);
    rest_.clear();
    data = joined;
  }
  while (!data.empty()) {
    // A control code can select a code page without two-byte characters.
    const bool has_double_byte = codepage_->double_byte() != nullptr;
    if (has_double_byte && (data[0] == kShiftOut || data[0] == kShiftIn)) {
      // On the screen, these codes also have the width of one space.
      shifted_ = data[0] == kShiftOut;
      put(U' ', false);
      data = data.subspan(1);
      continue;
    }
    if (has_double_byte && (shifted_ || pairs_) && data[0] >= kSpace) {
      if (data.size() < 2) {
        rest_.assign(data.begin(), data.end());
        return;
      }
      print_double(read16(data, 0));
      data = data.subspan(2);
      continue;
    }
    if (data[0] >= kSpace) {
      print(data[0], apl_);
      data = data.subspan(1);
      continue;
    }
    const std::size_t length = length_of(data);
    if (length == 0 || length > data.size()) {
      rest_.assign(data.begin(), data.end());
      return;
    }
    control(data.first(length));
    data = data.subspan(length);
  }
}

void ScsReader::print(std::uint8_t byte, bool apl) {
  char32_t character = 0;
  if (apl) {
    character = apl_to_unicode(byte);
    byte = kNul;
  }
  switch (byte) {
    case kNul: break;
    case kRequiredSpace:
    case kExpandedSpace:
      // Some code pages have a character in these places.
      character = codepage_->to_unicode(byte);
      character = character == U'\u00a0' ? U' ' : character;
      break;
    case kSyllableHyphen: character = U'-'; break;
    case kEightOnes: return;
    default: character = codepage_->to_unicode(byte); break;
  }
  put(character < 0x20 ? substitute_ : character, false);
}

void ScsReader::print_double(int code) {
  const char32_t character = codepage_->double_byte()->to_unicode(static_cast<std::uint16_t>(code));
  if (character != 0 && character != U'\u3000') {
    put(character, true);
    return;
  }
  put(U' ', false);
  put(U' ', false);
}

std::size_t ScsReader::length_of(ByteView data) const {
  switch (data[0]) {
    case kSelect:
    case kGraphicEscape: return 2;
    case kOperator:
    case kSetAttribute:
    case kPosition: return 3;
    case kTransparent: return data.size() < 2 ? 0 : 2u + data[1];
    case kFormat:
      if (data.size() < 2 || (data.size() < 3 && data[1] != kStartOfFormat)) {
        return 0;
      }
      // The length byte counts itself.
      return data[1] == kStartOfFormat ? 2 : 2u + std::max<std::size_t>(data[2], 1);
    default: return 1;
  }
}

void ScsReader::control(ByteView code) {
  switch (code[0]) {
    case kSelect:
      if (const int channel = channel_of(code[1]); channel != 0) {
        pages_.skip_to_channel(channel);
      }
      break;
    case kHorizontalTab: pages_.tab(); break;
    case kGraphicEscape: print(code[1], true); break;
    case kSuperscript: pages_.shift(-pages_.line_height() / 3); break;
    case kSubscript: pages_.shift(pages_.line_height() / 3); break;
    case kVerticalTab: pages_.vertical_tab(); break;
    case kFormFeed: pages_.form_feed(); break;
    case kRequiredFormFeed:
      pages_.set_indent(0);
      pages_.form_feed();
      break;
    case kCarriageReturn: pages_.carriage_return(); break;
    case kRequiredNewLine:
    case kIndexReturn: pages_.set_indent(0); [[fallthrough]];
    case kNewLine:
    case kFileSeparator:
    case kGroupSeparator:
    case kRecordSeparator: pages_.new_line(); break;
    case kLineFeed: pages_.line_feed(); break;
    case kBackspace:
    case kNumericBackspace: pages_.backspace(); break;
    case kUnitSeparator:
    case kSubstituteCode: pages_.put(U' '); break;
    case kWordUnderscore: pages_.underline_word(); break;
    case kIndentTab: pages_.indent(); break;
    case kSetAttribute: set_attribute(code[1], code[2]); break;
    case kPosition: move(code[1], code[2]); break;
    case kTransparent: transparent(code.subspan(2)); break;
    case kFormat:
      if (code.size() >= 3) {
        format(code[1], code.subspan(3));
      }
      break;
    default: break;  // The other codes are for other devices.
  }
}

void ScsReader::format(std::uint8_t group, ByteView data) {
  switch (group) {
    case kHorizontalFormat:
      // The right margin is for an operator at a keyboard. The left margin is
      // the first tab stop.
      pages_.set_horizontal(parameter(data, 0), parameter(data, 1), parameters(data, 3));
      break;
    case kVerticalFormat:
      pages_.set_vertical(parameter(data, 0), parameter(data, 1), parameter(data, 2), parameters(data, 3));
      break;
    case kLineDensity: pages_.set_line_height(parameter(data, 0) * kInch / 72); break;
    case kErrorAction: {
      const char32_t character = data.empty() ? 0 : codepage_->to_unicode(data[0]);
      substitute_ = character < 0x20 ? U'-' : character;
      break;
    }
    case kPageFormat:
      if (!data.empty()) {
        page_format(data[0], data.subspan(1));
      }
      break;
    default: break;
  }
}

void ScsReader::page_format(std::uint8_t type, ByteView data) {
  if (type == kPrintDensity) {
    const int density = data.size() < 2 ? 0 : read16(data, 0);
    pages_.set_pitch(density > 0 && density <= 255 ? kInch / density : 0);
  }
}

/// Do Set Attribute for the characters that follow.
void ScsReader::set_attribute(std::uint8_t type, std::uint8_t value) {
  PrintStyle& style = pages_.style;
  switch (type) {
    case ds3270::kResetAll:
      style = {};
      apl_ = pairs_ = false;
      break;
    case ds3270::kHighlight:
      style.reverse = value == ds3270::kReverse;
      style.underline = value == ds3270::kUnderscore;
      style.bold = value == ds3270::kIntensify;
      break;
    case ds3270::kForeground: style.color = print_color(value); break;
    case ds3270::kCharacterSet:
      apl_ = value == ds3270::kAplSet;
      pairs_ = value == ds3270::kDoubleByteSet;
      break;
    default: break;
  }
}

/// Do Presentation Position.
/// @param function  The direction, and if the value is a place or a distance.
/// @param value     The number of columns or lines. 0 has no function.
void ScsReader::move(std::uint8_t function, int value) {
  if (value == 0) {
    return;
  }
  // The second code of each pair also erases on a display. A printer only moves.
  switch (function) {
    case 0xc0:
    case 0xc2:
      // The columns start at the left side, also after a change of the pitch.
      pages_.carriage_return();
      pages_.to_column(value);
      break;
    case 0xc4:
    case 0xc6: pages_.to_line(value); break;
    case 0xc8:
    case 0x4a: pages_.to_column(pages_.column() + value); break;
    case 0x4c:
    case 0x4e: pages_.to_line(std::min(pages_.line() + value, pages_.lines())); break;
    default: break;
  }
}

/// Use data that has no control codes of the SCS.
void ScsReader::transparent(ByteView data) {
  if (options_.ascii_transparent) {
    pages_.put_data(data);
    return;
  }
  for (const std::uint8_t byte : data) {
    if (byte < kSpace) {
      pages_.put(U'-');
    } else {
      print(byte);
    }
  }
}

}  // namespace openpcomm
