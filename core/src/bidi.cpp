// SPDX-License-Identifier: AGPL-3.0-only
// The order follows the main rules of the Unicode bidirectional algorithm, UAX
// #9, for one line without control characters.
#include "openpcomm/bidi.h"

#include <algorithm>
#include <array>
#include <numeric>

namespace openpcomm {

namespace {

constexpr char32_t kTatweel = 0x640, kShadda = 0x651, kJoinedShadda = 0xfe7d, kLam = 0x644;
constexpr char32_t kFirstShape = 0xfe80, kFirstLigature = 0xfef5, kLastShape = 0xfefc;

/// The number of shapes of the letters from U+0621 to U+064A, in the order of
/// the Unicode block Arabic Presentation Forms-B. 0 is not a letter.
constexpr std::array<std::uint8_t, 42> kShapeCounts = {
    1, 2, 2, 2, 2, 4, 2, 4, 2, 4, 4, 4, 4, 4, 2, 2, 2, 2, 4, 4, 4,  // Hamza to Sad.
    4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 2, 2, 4,  // Dad to Yeh.
};
constexpr char32_t kFirstLetter = 0x621;

/// The letters that join with Lam, in the order of their Unicode shapes.
constexpr std::array<char32_t, 4> kAlefs = {0x622, 0x623, 0x625, 0x627};

/// The places of the shapes after the first one of a letter.
enum Shape { kIsolated, kFinal, kInitial, kMedial };

/// Return the number of shapes of a letter.
int shape_count(char32_t letter) {
  return letter >= kFirstLetter && letter < kFirstLetter + kShapeCounts.size() ? kShapeCounts[letter - kFirstLetter] : 0;
}

/// Return the first shape of a letter.
char32_t first_shape(char32_t letter) {
  return std::accumulate(kShapeCounts.begin(), kShapeCounts.begin() + (letter - kFirstLetter), kFirstShape);
}

/// Return true if a letter can join with the next one.
bool joins_next(char32_t letter) { return shape_count(letter) == 4 || letter == kTatweel; }
/// Return true if a letter can join with the one before.
bool joins_previous(char32_t letter) { return shape_count(letter) >= 2 || letter == kTatweel; }

/// Find the letter next to a place. Shadda has no effect on its neighbors.
/// @param step  -1 for the letter before, or 1 for the letter after.
/// @return 0 if there is none.
char32_t neighbor(std::u32string_view text, std::size_t place, int step) {
  for (std::ptrdiff_t at = static_cast<std::ptrdiff_t>(place) + step; at >= 0 && at < static_cast<std::ptrdiff_t>(text.size());
       at += step) {
    if (text[static_cast<std::size_t>(at)] != kShadda) {
      return text[static_cast<std::size_t>(at)];
    }
  }
  return 0;
}

/// Return true for a character that can be part of a number, between digits.
bool is_separator(char32_t c) { return std::u32string_view(U".,:/+-\u060c").find(c) != std::u32string_view::npos; }

/// Give the two brackets around a text one direction, as the rule N0 of the
/// algorithm does.
/// @param types  The direction of each character. The function changes it.
/// @param base   The direction of the text.
void pair_brackets(std::u32string_view text, std::vector<TextDirection>& types, TextDirection base) {
  using enum TextDirection;
  const TextDirection opposite = base == Left ? Right : Left;
  const auto side = [&types](std::size_t at) { return types[at] == Number ? Right : types[at]; };
  std::vector<std::size_t> open;
  for (std::size_t end = 0; end < text.size(); ++end) {
    const bool opens = std::u32string_view(U"([{").find(text[end]) != std::u32string_view::npos;
    const bool closes = std::u32string_view(U")]}").find(text[end]) != std::u32string_view::npos;
    if (opens) {
      open.push_back(end);
    }
    if (!closes || open.empty() || mirrored(text[open.back()]) != text[end]) {
      continue;
    }
    const std::size_t start = open.back();
    open.pop_back();
    bool has_base = false, has_opposite = false;
    for (std::size_t i = start + 1; i < end; ++i) {
      has_base = has_base || side(i) == base;
      has_opposite = has_opposite || side(i) == opposite;
    }
    TextDirection before = base;
    for (std::size_t i = 0; i < start; ++i) {
      before = types[i] == Neutral ? before : side(i);
    }
    if (has_base || has_opposite) {
      types[start] = types[end] = has_base ? base : before;
    }
  }
}

/// Return the level of each character. An even level goes from left to right.
std::vector<std::uint8_t> levels_of(std::u32string_view text, bool right_to_left) {
  using enum TextDirection;
  const TextDirection base = right_to_left ? Right : Left;
  std::vector<TextDirection> types(text.size());
  std::ranges::transform(text, types.begin(), direction_of);
  for (std::size_t i = 1; i + 1 < text.size(); ++i) {
    if (is_separator(text[i]) && types[i - 1] == Number && types[i + 1] == Number) {
      types[i] = Number;
    }
  }
  // A number after Latin letters is a part of their text.
  TextDirection strong = base;
  for (TextDirection& type : types) {
    strong = type == Left || type == Right ? type : strong;
    type = type == Number && strong == Left ? Left : type;
  }
  pair_brackets(text, types, base);
  // A neutral character between two texts with one direction is a part of it.
  const auto side = [](TextDirection type) { return type == Number ? Right : type; };
  for (std::size_t start = 0; start < types.size();) {
    std::size_t end = start;
    while (end < types.size() && types[end] == Neutral) {
      ++end;
    }
    const TextDirection before = start == 0 ? base : side(types[start - 1]);
    const TextDirection after = end == types.size() ? base : side(types[end]);
    std::fill(types.begin() + static_cast<std::ptrdiff_t>(start), types.begin() + static_cast<std::ptrdiff_t>(end),
              before == after ? before : base);
    start = end + 1;
  }
  std::vector<std::uint8_t> out(types.size());
  std::ranges::transform(types, out.begin(), [&](TextDirection type) -> std::uint8_t {
    return type == Right ? 1 : type == Number || right_to_left ? 2 : 0;
  });
  return out;
}

}  // namespace

TextDirection direction_of(char32_t c) {
  const bool hindi_digit = c >= 0x660 && c <= 0x669;
  if ((c >= U'0' && c <= U'9') || hindi_digit) {
    return TextDirection::Number;
  }
  const bool arabic_sign = c == 0x60c;
  if (((c >= 0x5be && c <= 0x6ff) || (c >= 0xfb1d && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfefc)) && !arabic_sign) {
    return TextDirection::Right;
  }
  const bool letter = (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= 0xc0 && c != 0xd7 && c != 0xf7 && c < 0x2000);
  return letter && !arabic_sign ? TextDirection::Left : TextDirection::Neutral;
}

bool is_arabic(char32_t c) { return (c >= kFirstLetter && c <= 0x652) || (c >= 0xfe70 && c <= kLastShape); }

char32_t mirrored(char32_t character) {
  constexpr std::u32string_view kPairs = U"()<>[]{}\u00ab\u00bb";
  const std::size_t found = kPairs.find(character);
  return found == std::u32string_view::npos ? character : kPairs[found ^ 1];
}

std::vector<int> screen_order(std::u32string_view text, bool right_to_left) {
  const std::vector<std::uint8_t> levels = levels_of(text, right_to_left);
  std::vector<int> out(text.size());
  std::iota(out.begin(), out.end(), 0);
  // On a screen from right to left, level 1 already has the correct order.
  for (int level = 2; level > (right_to_left ? 1 : 0); --level) {
    for (std::size_t start = 0; start < levels.size(); ++start) {
      std::size_t end = start;
      while (end < levels.size() && levels[end] >= level) {
        ++end;
      }
      std::reverse(out.begin() + static_cast<std::ptrdiff_t>(start), out.begin() + static_cast<std::ptrdiff_t>(end));
      start = end;
    }
  }
  return out;
}

std::u32string change_order(std::u32string_view text, bool right_to_left) {
  const std::vector<std::uint8_t> levels = levels_of(text, right_to_left);
  std::u32string out;
  for (const int place : screen_order(text, right_to_left)) {
    const char32_t character = text[static_cast<std::size_t>(place)];
    // The screen shows the signs of its own direction correctly.
    const bool other = (levels[static_cast<std::size_t>(place)] & 1) != (right_to_left ? 1 : 0);
    out.push_back(other ? mirrored(character) : character);
  }
  return out;
}

std::u32string shape_arabic(std::u32string_view text, std::size_t joins) {
  const std::u32string letters = remove_shapes(text);
  std::u32string out;
  for (std::size_t i = 0; i < letters.size(); ++i) {
    const char32_t letter = letters[i];
    const bool before = joins_next(neighbor(letters, i, -1));
    const auto alef = i + 1 < std::min(letters.size(), joins) ? std::ranges::find(kAlefs, letters[i + 1]) : kAlefs.end();
    if (letter == kLam && alef != kAlefs.end()) {
      out.push_back(kFirstLigature + 2 * static_cast<char32_t>(alef - kAlefs.begin()) + (before ? kFinal : kIsolated));
      ++i;
      continue;
    }
    const bool after = joins_next(letter) && joins_previous(neighbor(letters, i, 1));
    if (letter == kShadda) {
      out.push_back(before && joins_previous(neighbor(letters, i, 1)) ? kJoinedShadda : kShadda);
    } else if (const int count = shape_count(letter); count == 0) {
      out.push_back(letter);
    } else {
      const bool has_before = before && count > 1;
      out.push_back(first_shape(letter) + (after ? (has_before ? kMedial : kInitial) : has_before ? kFinal : kIsolated));
    }
  }
  return out;
}

char32_t shown_shape(char32_t letter, char32_t right) {
  const auto place_of = [](char32_t shape) {
    const std::u32string plain = remove_shapes({&shape, 1});
    const bool is_shape = plain.size() == 1 && plain[0] != shape && shape_count(plain[0]) > 0;
    return is_shape ? shape - first_shape(plain[0]) : char32_t{kIsolated};
  };
  const bool joined = right == kTatweel || place_of(right) >= kInitial;
  if (const int count = shape_count(letter); count > 0) {
    return first_shape(letter) + (joined && count > 1 ? kFinal : kIsolated);
  }
  return letter + (joined && letter != kTatweel && place_of(letter) == kInitial ? kMedial - kInitial : 0);
}

std::u32string remove_shapes(std::u32string_view text) {
  std::u32string out;
  for (const char32_t character : text) {
    if (character == kJoinedShadda) {
      out.push_back(kShadda);
    } else if (character >= kFirstLigature && character <= kLastShape) {
      out.push_back(kLam);
      out.push_back(kAlefs[(character - kFirstLigature) / 2]);
    } else if (character >= kFirstShape && character < kFirstLigature) {
      char32_t letter = kFirstLetter, first = kFirstShape;
      while (character >= first + static_cast<char32_t>(shape_count(letter))) {
        first += static_cast<char32_t>(shape_count(letter++));
      }
      out.push_back(letter);
    } else {
      out.push_back(character);
    }
  }
  return out;
}

std::u32string similar_shapes(char32_t shape) {
  std::u32string out(1, shape);
  if (shape >= kFirstLigature && shape <= kLastShape) {
    out.push_back(((shape - kFirstLigature) ^ 1) + kFirstLigature);
    return out;
  }
  const std::u32string letter = remove_shapes(out);
  if (const int count = shape_count(letter[0]); count > 0 && letter[0] != shape) {
    // A code page often has one code for the isolated and the final shape, and
    // one code for the initial and the medial shape.
    const char32_t first = first_shape(letter[0]);
    const char32_t place = shape - first;
    out.push_back(first + (place ^ 1));
    if (place <= kFinal) {
      out.push_back(letter[0]);
    } else {
      out += {first + kIsolated, letter[0]};
    }
  } else if (letter[0] != shape) {
    out.push_back(letter[0]);
  }
  return out;
}

}  // namespace openpcomm
