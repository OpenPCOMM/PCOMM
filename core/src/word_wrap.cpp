// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/word_wrap.h"

#include <algorithm>

namespace openpcomm {

namespace {

constexpr std::uint8_t kBlank = 0x40;

/// Return the number of characters for the next line.
/// @param text    The characters that are not in a line.
/// @param length  The length of the line.
/// @param words   True to keep words in one line.
/// @return 0 if a word is longer than the line.
std::size_t fitting(ByteView text, std::size_t length, bool words) {
  if (text.size() <= length) {
    return text.size();
  }
  // A blank at the end of the line, or at the start of the next one, makes
  // the division correct.
  while (words && length > 0 && text[length] != kBlank && text[length - 1] != kBlank) {
    --length;
  }
  return length;
}

/// Find the positions with or without the function for words.
std::optional<std::vector<int>> lay_out(ByteView text, std::span<const LineSpan> lines, bool words) {
  std::vector<int> out;
  int end = lines.empty() ? 0 : lines.front().start;
  for (const LineSpan& line : lines) {
    const std::size_t count = fitting(text, static_cast<std::size_t>(line.length), words);
    if (count == 0) {
      break;
    }
    for (std::size_t i = 0; i < count; ++i) {
      out.push_back(line.start + static_cast<int>(i));
    }
    text = text.subspan(count);
    // After a full line, the cursor goes to the start of the next line.
    const bool full = count == static_cast<std::size_t>(line.length) && &line != &lines.back();
    end = full ? (&line)[1].start : line.start + static_cast<int>(count);
  }
  if (!text.empty()) {
    return std::nullopt;
  }
  out.push_back(end);
  return out;
}

}  // namespace

std::optional<std::vector<int>> lay_out_words(ByteView text, std::span<const LineSpan> lines) {
  auto out = lay_out(text, lines, true);
  return out ? out : lay_out(text, lines, false);
}

}  // namespace openpcomm
