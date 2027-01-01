// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer_text.h"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

#include "ind_file_tables.h"
#include "openpcomm/utf8.h"
#include "pc_codepage_tables.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// PcCodePage

PcCodePage::PcCodePage(int number, const std::uint16_t* unicode) : number_(number), unicode_(unicode) {
  for (int i = 0; unicode != nullptr && i < 0x80; ++i) {
    if (unicode[i] != 0) {
      bytes_.emplace(unicode[i], static_cast<std::uint8_t>(0x80 + i));
    }
  }
}

const std::vector<PcCodePage>& PcCodePage::all() {
  static const std::vector<PcCodePage> pages = [] {
    std::vector<PcCodePage> out{PcCodePage(kUtf8, nullptr)};
    for (const auto& data : std::span(tables::kPcCodePages, tables::kPcCodePageCount)) {
      out.push_back(PcCodePage(data.number, data.unicode));
    }
    return out;
  }();
  return pages;
}

const PcCodePage* PcCodePage::find(int number) {
  const auto found = std::ranges::find(all(), number, &PcCodePage::number_);
  return found == all().end() ? nullptr : &*found;
}

std::vector<int> PcCodePage::numbers() {
  std::vector<int> out;
  for (const PcCodePage& page : all()) {
    out.push_back(page.number_);
  }
  return out;
}

void PcCodePage::append(Bytes& out, char32_t character) const {
  if (character < 0x80) {
    out.push_back(static_cast<std::uint8_t>(character));
  } else if (number_ == kUtf8) {
    std::string text;
    append_utf8(text, character);
    out.insert(out.end(), text.begin(), text.end());
  } else {
    const auto found = bytes_.find(character);
    out.push_back(found == bytes_.end() ? '?' : found->second);
  }
}

// ---------------------------------------------------------------------------
// TransferText

namespace {

constexpr std::uint8_t kEndOfFile = 0x1a;

/// Return true for a character that IND$FILE does not change with the code
/// page: the control characters. X'9F' and X'FF' have the opposite places.
bool is_control(int character) { return character < 0x20 || (character >= 0x7f && character < 0x9f); }

/// Return the number of bytes that a UTF-8 character needs, from its first
/// byte.
std::size_t utf8_length(std::uint8_t first) { return first >= 0xf0 ? 4 : first >= 0xe0 ? 3 : first >= 0xc2 ? 2 : 1; }

}  // namespace

TransferText::TransferText(const Options& options) : options_(options) {
  for (int i = 0; i < 256; ++i) {
    to_host_[i] = host_byte(static_cast<char32_t>(i));
    const char32_t character = is_control(i) ? i : i == 0xff ? 0x9f : options_.host->to_unicode(tables::kIndAsciiToEbcdic[i]);
    options_.local->append(to_local_[i], character == 0 && i != 0 ? U'?' : character);
  }
  for (const auto& [character, code] : options_.changes) {
    Bytes& text = to_local_[tables::kIndEbcdicToAscii[code]];
    text.clear();
    options_.local->append(text, character);
  }
}

/// Return the byte that gives the host a character.
std::uint8_t TransferText::host_byte(char32_t character) const {
  if (const auto change = std::ranges::find(options_.changes, character, &TranslationChanges::value_type::first);
      change != options_.changes.end()) {
    return tables::kIndEbcdicToAscii[change->second];
  }
  if (is_control(static_cast<int>(character))) {
    return static_cast<std::uint8_t>(character);
  }
  if (character == 0x9f) {
    return 0xff;
  }
  const auto code = options_.host->from_unicode(character);
  return code ? tables::kIndEbcdicToAscii[*code] : '?';
}

/// Start or end a part with two-byte characters for the host.
/// @param wide  True before a two-byte character.
void TransferText::shift(Bytes& out, bool wide) {
  if (std::exchange(wide_to_host_, wide) != wide) {
    // The table of IND$FILE does not change these codes.
    out.push_back(wide ? kShiftOut : kShiftIn);
  }
}

/// Add one character for the host.
void TransferText::add(Bytes& out, char32_t character) {
  constexpr char32_t kByteOrderMark = 0xfeff;
  if (std::exchange(first_, false) && character == kByteOrderMark) {
    return;
  }
  if (options_.lines && character == U'\n' && last_ != U'\r') {
    out.push_back('\r');
  }
  last_ = character;
  const DoubleBytePage* const pairs = options_.host->double_byte();
  const auto is_changed = [&] {
    return std::ranges::find(options_.changes, character, &TranslationChanges::value_type::first) != options_.changes.end();
  };
  if (pairs != nullptr && character >= to_host_.size() && !options_.host->from_unicode(character) && !is_changed()) {
    if (const auto code = pairs->from_unicode(character)) {
      shift(out, true);
      out.push_back(tables::kIndEbcdicToAscii[*code >> 8]);
      out.push_back(tables::kIndEbcdicToAscii[*code & 0xff]);
      return;
    }
  }
  shift(out, false);
  out.push_back(character < to_host_.size() ? to_host_[character] : host_byte(character));
}

Bytes TransferText::to_host(ByteView text, bool last) {
  Bytes out;
  out.reserve(text.size() + text.size() / 16);
  if (options_.local->number() != PcCodePage::kUtf8) {
    for (const std::uint8_t byte : text) {
      const char32_t character = options_.local->to_unicode(byte);
      add(out, character == 0 && byte != 0 ? U'?' : character);
    }
    if (last) {
      shift(out, false);
    }
    return out;
  }
  rest_.append(text.begin(), text.end());
  std::string_view left = rest_;
  while (!left.empty() && (last || left.size() >= utf8_length(static_cast<std::uint8_t>(left[0])))) {
    add(out, take_utf8(left));
  }
  rest_.erase(0, rest_.size() - left.size());
  if (last) {
    shift(out, false);
  }
  return out;
}

/// Use a byte from the host if it is part of two-byte characters.
/// @return False if the byte is a character of one byte.
bool TransferText::take_pair(Bytes& out, std::uint8_t byte) {
  if (byte == kShiftOut || byte == kShiftIn || (wide_to_local_ && (byte == '\r' || byte == '\n'))) {
    // A record that is too short can end without the Shift In.
    wide_to_local_ = byte == kShiftOut;
    half_.reset();
    return byte == kShiftOut || byte == kShiftIn;
  }
  if (!wide_to_local_) {
    return false;
  }
  if (!half_) {
    half_ = byte;
    return true;
  }
  const int code = tables::kIndAsciiToEbcdic[*half_] << 8 | tables::kIndAsciiToEbcdic[byte];
  half_.reset();
  const char32_t character = options_.host->double_byte()->to_unicode(static_cast<std::uint16_t>(code));
  options_.local->append(out, character == 0 ? U'?' : character);
  return true;
}

Bytes TransferText::to_local(ByteView data) {
  Bytes out;
  out.reserve(data.size() + data.size() / 16);
  const bool has_pairs = options_.host->double_byte() != nullptr;
  for (const std::uint8_t byte : data) {
    if (has_pairs && take_pair(out, byte)) {
      continue;
    }
    if (options_.lines && byte == kEndOfFile) {
      continue;
    }
    if (options_.lines && options_.local_line_feed) {
      // Keep a CR until the next byte shows that it is not part of CR LF.
      if (std::exchange(carriage_return_, byte == '\r') && byte != '\n') {
        append(out, to_local_['\r']);
      }
      if (carriage_return_) {
        continue;
      }
    }
    append(out, to_local_[byte]);
  }
  return out;
}

}  // namespace openpcomm
