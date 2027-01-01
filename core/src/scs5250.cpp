// SPDX-License-Identifier: AGPL-3.0-only
// The codes are in the table "Supported SCS Commands" of the Personal
// Communications Administrator's Guide and Reference.
#include <algorithm>

#include "openpcomm/scs.h"

namespace openpcomm {

namespace {

/// The control codes that only 5250 hosts have.
constexpr std::uint8_t kAsciiTransparent = 0x03, kUnitBackspace = 0x1a;

/// The groups after X'2B'.
enum Group : std::uint8_t { kFontGroup = 0xd1, kPageGroup = 0xd2, kUnderlineGroup = 0xd4 };

/// The types in the group kFontGroup.
enum FontType : std::uint8_t {
  kCharacterSet = 0x01,
  kFontId = 0x05,
  kLocalCharacterSet = 0x81,
  kBeginEmphasis = 0x8a,
  kEndEmphasis = 0x8e,
};
/// The types in the group kPageGroup.
enum PageType : std::uint8_t {
  kTabStops = 0x01,
  kIndentLevel = 0x07,
  kLineSpacing = 0x09,
  kHorizontalMargins = 0x11,
  kLineDistance = 0x15,
  kCharacterDistance = 0x29,
  kPageSize = 0x40,
  kPageMedia = 0x48,
  kVerticalMargins = 0x49,
};
/// The types in the group kUnderlineGroup.
enum UnderlineType : std::uint8_t { kBeginUnderscore = 0x0a, kEndUnderscore = 0x0e, kBeginOverstrike = 0x72, kEndOverstrike = 0x76 };

/// Return two bytes as a number, or 0 if they are not there.
int number_at(ByteView data, std::size_t index) { return index + 1 < data.size() ? read16(data, index) : 0; }

/// Return the width of the characters of a font, in 1/1440 inch. The numbers
/// of the fonts are in groups for each width.
/// @param font  The global font identifier.
int pitch_of_font(int font) {
  struct Range {
    int last, pitch;
  };
  static constexpr Range kRanges[] = {{65, 144}, {200, 120}, {210, 108}, {239, 96}, {246, 288}, {259, 84}, {289, 72}, {299, 54}};
  const auto* const found = std::ranges::find_if(kRanges, [font](const Range& range) { return font <= range.last; });
  return found == std::end(kRanges) ? 0 : found->pitch;
}

/// Return true if the usual name of a font has the word bold.
bool is_bold(int font) {
  static constexpr int kBold[] = {39, 46, 69, 72, 110, 111, 159, 245, 253};
  return std::ranges::find(kBold, font) != std::end(kBold);
}

}  // namespace

void Scs5250Reader::reset() {
  ScsReader::reset();
  codepage_ = initial_page_;
  overstrike_ = 0;
}

std::size_t Scs5250Reader::length_of(ByteView data) const {
  if (data[0] == kAsciiTransparent) {
    return data.size() < 2 ? 0 : 2u + data[1];
  }
  return ScsReader::length_of(data);
}

void Scs5250Reader::control(ByteView code) {
  switch (code[0]) {
    case kAsciiTransparent: pages_.put_data(code.subspan(2)); break;
    case kUnitBackspace: pages_.move_left(kInch / 60); break;
    default: ScsReader::control(code); break;
  }
}

void Scs5250Reader::put(char32_t character, bool wide) {
  ScsReader::put(character, wide);
  if (overstrike_ != 0) {
    for (int columns = wide ? 2 : 1; columns > 0; --columns) {
      pages_.backspace();
    }
    ScsReader::put(overstrike_, wide);
  }
}

void Scs5250Reader::format(std::uint8_t group, ByteView data) {
  if (data.empty() || group == kPageGroup || (group != kFontGroup && group != kUnderlineGroup)) {
    ScsReader::format(group, data);
    return;
  }
  const std::uint8_t type = data[0];
  const ByteView values = data.subspan(1);
  if (group == kFontGroup) {
    font(type, values);
    return;
  }
  switch (type) {
    case kBeginUnderscore: pages_.style.underline = true; break;
    case kEndUnderscore: pages_.style.underline = false; break;
    case kBeginOverstrike: overstrike_ = values.size() > 1 ? codepage_->to_unicode(values[1]) : U'/'; break;
    case kEndOverstrike: overstrike_ = 0; break;
    default: break;
  }
}

/// Do a code for the font or the character set.
/// @param type    A value of FontType.
/// @param values  The parameters.
void Scs5250Reader::font(std::uint8_t type, ByteView values) {
  switch (type) {
    case kCharacterSet: {
      const CodePage* const page = CodePage::find(number_at(values, 2));
      codepage_ = page != nullptr ? page : initial_page_;
      break;
    }
    case kLocalCharacterSet: codepage_ = initial_page_; break;
    case kFontId: {
      const int id = number_at(values, 0), width = number_at(values, 2);
      pages_.set_pitch(width > 0 ? width : pitch_of_font(id));
      pages_.style.bold = is_bold(id);
      break;
    }
    case kBeginEmphasis: pages_.style.bold = true; break;
    case kEndEmphasis: pages_.style.bold = false; break;
    default: break;
  }
}

void Scs5250Reader::page_format(std::uint8_t type, ByteView data) {
  const int first = data.empty() ? 0 : data[0];
  switch (type) {
    case kTabStops: {
      // The stops come after a byte for the type of their unit.
      const auto stops = data.subspan(std::min<std::size_t>(data.size(), 1));
      pages_.set_tabs(std::vector<int>(stops.begin(), stops.end()));
      break;
    }
    case kIndentLevel: pages_.set_indent(first); break;
    case kLineSpacing: pages_.set_half_lines(first); break;
    case kHorizontalMargins: pages_.set_horizontal_margins(number_at(data, 0), number_at(data, 2)); break;
    case kVerticalMargins: pages_.set_vertical_margins(number_at(data, 0), number_at(data, 2)); break;
    case kLineDistance: pages_.set_line_height(number_at(data, 0)); break;
    case kCharacterDistance: {
      constexpr int kProportional = 11, kDefault = 255;
      const int density = number_at(data, 0);
      pages_.set_pitch(density == kProportional ? kInch / 12 : density > 0 && density < kDefault ? kInch / density : 0);
      break;
    }
    case kPageSize: pages_.set_page_size({number_at(data, 0), number_at(data, 2)}); break;
    case kPageMedia:
      if (data.size() > 2) {
        pages_.set_drawer(data[2]);
      }
      break;
    default: ScsReader::page_format(type, data); break;
  }
}

}  // namespace openpcomm
