// SPDX-License-Identifier: AGPL-3.0-only
#include "file_text.h"

#include "openpcomm/utf8.h"

namespace openpcomm {

std::string decode_marked_text(const std::string& text) {
  if (text.starts_with("\xef\xbb\xbf")) {
    return text.substr(3);
  }
  const bool little = text.starts_with("\xff\xfe");
  if (!little && !text.starts_with("\xfe\xff")) {
    return text;
  }
  const auto unit = [&](std::size_t at) {
    const auto first = static_cast<unsigned char>(text[at]);
    const auto second = static_cast<unsigned char>(text[at + 1]);
    return static_cast<char32_t>(little ? second << 8 | first : first << 8 | second);
  };
  std::string out;
  for (std::size_t at = 2; at + 1 < text.size(); at += 2) {
    char32_t c = unit(at);
    if (c >= 0xd800 && c < 0xdc00 && at + 3 < text.size()) {
      at += 2;
      c = 0x10000 + ((c - 0xd800) << 10) + (unit(at) & 0x3ff);
    }
    append_utf8(out, c);
  }
  return out;
}

std::string decode_text(const std::string& bytes) {
  const std::string text = decode_marked_text(bytes);
  bool is_utf8 = true;
  for (std::string_view rest = text; !rest.empty() && is_utf8;) {
    const std::size_t size = rest.size();
    // take_utf8() returns the value of one byte if it is not correct.
    is_utf8 = take_utf8(rest) < 0x80 || size - rest.size() > 1;
  }
  if (is_utf8) {
    return text;
  }
  std::string out;
  for (const char c : text) {
    append_utf8(out, from_ansi(static_cast<std::uint8_t>(c)));
  }
  return out;
}

char32_t from_ansi(std::uint8_t byte) {
  constexpr char16_t kSpecial[32] = {0x20ac, 0x81,   0x201a, 0x192,  0x201e, 0x2026, 0x2020, 0x2021,
                                     0x2c6,  0x2030, 0x160,  0x2039, 0x152,  0x8d,   0x17d,  0x8f,
                                     0x90,   0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                     0x2dc,  0x2122, 0x161,  0x203a, 0x153,  0x9d,   0x17e,  0x178};
  return byte >= 0x80 && byte < 0xa0 ? kSpecial[byte - 0x80] : byte;
}

}  // namespace openpcomm
