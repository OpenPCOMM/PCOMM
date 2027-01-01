// SPDX-License-Identifier: AGPL-3.0-only
// Functions for the ASCII text of files. The language of the system has no
// effect on them.
#pragma once

#include <algorithm>
#include <string>
#include <string_view>

namespace openpcomm::ascii {

/// Return a letter in lower case.
constexpr char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

/// Return a text in lower case.
inline std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char c) { return lower(c); });
  return out;
}

/// Return true if two texts are the same except for the case.
inline bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, [](char left, char right) { return lower(left) == lower(right); });
}

/// Remove the spaces at the two ends of a text.
constexpr std::string_view trim(std::string_view text) {
  constexpr std::string_view kSpaces = " \t\r";
  const std::size_t first = text.find_first_not_of(kSpaces);
  return first == std::string_view::npos ? std::string_view{}
                                         : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

}  // namespace openpcomm::ascii
