// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/codepage.h"

#include <algorithm>
#include <span>

#include "codepage_tables.h"
#include "openpcomm/bidi.h"

namespace openpcomm {

namespace {

/// The replacement for a character that the code page does not have.
constexpr std::uint8_t kSubstitute = 0x3f;

/// Return the other form of a character, or 0. Windows and the host tables
/// use different Unicode characters for the same sign.
char32_t other_form(char32_t character) {
  static constexpr char32_t kForms[][2] = {
      {0xff5e, 0x301c}, {0x2225, 0x2016}, {0xff0d, 0x2212}, {0x2014, 0x2015},
      {0xffe0, 0x00a2}, {0xffe1, 0x00a3}, {0xffe2, 0x00ac}, {0xffe4, 0x00a6},
  };
  for (const auto& form : kForms) {
    if (form[0] == character || form[1] == character) {
      return form[0] == character ? form[1] : form[0];
    }
  }
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Two-byte characters

std::uint32_t DoubleBytePage::charset_id() const { return data_.charset; }

char32_t DoubleBytePage::to_unicode(std::uint16_t code) const {
  const int first = (code >> 8) - 0x40, second = (code & 0xff) - 0x40;
  return first < 0 || second < 0 ? 0 : data_.rows[data_.places[first]][second];
}

/// Return the code for each character up to U+FFFF.
const std::vector<std::uint16_t>& DoubleBytePage::codes() const {
  if (codes_.empty()) {
    codes_.resize(0x10000);
    // From high to low, thus the first code of a character wins.
    for (int code = 0xffff; code >= 0x4040; --code) {
      if (const char32_t character = to_unicode(static_cast<std::uint16_t>(code)); character != 0) {
        codes_[character] = static_cast<std::uint16_t>(code);
      }
    }
    for (std::size_t i = 0; i < data_.extra_count; ++i) {
      codes_[data_.extras[i][0]] = data_.extras[i][1];
    }
  }
  return codes_;
}

std::optional<std::uint16_t> DoubleBytePage::from_unicode(char32_t character) const {
  for (const char32_t form : {character, other_form(character)}) {
    if (form < 0x10000 && codes()[form] != 0) {
      return codes()[form];
    }
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// The code pages

CodePage::CodePage(int number, std::uint32_t charset_id, const std::uint16_t* unicode)
    : number_(number), charset_id_(charset_id), unicode_(unicode) {
  for (int byte = 0x40; byte < 0xff; ++byte) {
    if (unicode[byte] != 0) {
      // If two bytes have the same character, the first one wins.
      ebcdic_.emplace(unicode[byte], static_cast<std::uint8_t>(byte));
      right_to_left_ = right_to_left_ || direction_of(unicode[byte]) == TextDirection::Right;
    }
  }
  const std::span data(tables::kDoubleByte, tables::kDoubleByteCount);
  if (const auto found = std::ranges::find(data, number, &tables::DoubleByteData::number); found != data.end()) {
    double_byte_ = std::make_unique<DoubleBytePage>(*found);
  }
}

const std::vector<CodePage>& CodePage::all() {
  static const std::vector<CodePage> pages = [] {
    std::vector<CodePage> list;
    const auto add = [&list](std::span<const tables::CodePageData> pages) {
      for (const tables::CodePageData& data : pages) {
        list.push_back(CodePage(data.number, data.charset, data.unicode));
      }
    };
    add({tables::kCodePages, tables::kCodePageCount});
    add({tables::kIcuCodePages, tables::kIcuCodePageCount});
    std::ranges::sort(list, {}, &CodePage::number_);
    return list;
  }();
  return pages;
}

const CodePage* CodePage::find(int number) {
  const auto& pages = all();
  const auto found = std::ranges::find(pages, number, &CodePage::number_);
  return found == pages.end() ? nullptr : &*found;
}

std::vector<int> CodePage::numbers() {
  std::vector<int> list;
  for (const CodePage& page : all()) {
    list.push_back(page.number_);
  }
  return list;
}

std::optional<std::uint8_t> CodePage::from_unicode(char32_t character) const {
  const auto found = ebcdic_.find(character);
  if (found == ebcdic_.end()) {
    return std::nullopt;
  }
  return found->second;
}

std::optional<std::uint8_t> CodePage::from_shape(char32_t character) const {
  for (const char32_t shape : similar_shapes(character)) {
    if (const auto byte = from_unicode(shape)) {
      return byte;
    }
  }
  return std::nullopt;
}

Bytes CodePage::encode(const std::string& text) const {
  Bytes out;
  for (const char c : text) {
    out.push_back(from_unicode(static_cast<unsigned char>(c)).value_or(kSubstitute));
  }
  return out;
}

Bytes CodePage::encode(std::u32string_view text) const {
  Bytes out;
  bool shifted = false;
  const auto shift = [&](bool to) {
    if (shifted != to) {
      out.push_back(to ? kShiftOut : kShiftIn);
      shifted = to;
    }
  };
  for (const char32_t character : text) {
    const auto single = from_unicode(character);
    const auto pair = single || !double_byte_ ? std::nullopt : double_byte_->from_unicode(character);
    shift(pair.has_value());
    if (pair) {
      append16(out, *pair);
    } else {
      out.push_back(single.value_or(kSubstitute));
    }
  }
  shift(false);
  return out;
}

std::u32string CodePage::decode(ByteView data) const {
  std::u32string out;
  bool shifted = false;
  for (std::size_t at = 0; at < data.size(); ++at) {
    const std::uint8_t byte = data[at];
    if (double_byte_ && (byte == kShiftOut || byte == kShiftIn)) {
      shifted = byte == kShiftOut;
      continue;
    }
    char32_t character = 0;
    if (!shifted) {
      character = to_unicode(byte);
    } else if (at + 1 < data.size()) {
      character = double_byte_->to_unicode(static_cast<std::uint16_t>(read16(data, at++)));
    }
    out.push_back(character == 0 ? U' ' : character);
  }
  return out;
}

char32_t apl_to_unicode(std::uint8_t byte) { return tables::kApl[byte]; }

}  // namespace openpcomm
