// SPDX-License-Identifier: AGPL-3.0-only
// The data string of an EHLLAPI function in its two forms.
#pragma once

#include <algorithm>
#include <cstring>

#include "openpcomm/hllapi.h"

namespace openpcomm {

/// The place of an item in the standard and in the enhanced data string, from
/// 1. These are the numbers in the public manual.
struct HllapiPlace {
  int standard;
  int enhanced;
};

/// Reads and writes the items of a data string. Numbers have their low byte
/// first and can start at each address.
class Hllapi::Data {
 public:
  Data(char* data, bool enhanced) : data_(reinterpret_cast<std::uint8_t*>(data)), enhanced_(enhanced) {}

  char letter(HllapiPlace place) const { return static_cast<char>(*at(place)); }
  void set_letter(HllapiPlace place, char value) { *at(place) = static_cast<std::uint8_t>(value); }
  int word(HllapiPlace place) const { return static_cast<int>(number(place, 2)); }
  void set_word(HllapiPlace place, int value) { set_number(place, 2, static_cast<std::uint32_t>(value)); }
  std::uint32_t dword(HllapiPlace place) const { return number(place, 4); }
  void set_dword(HllapiPlace place, std::uint32_t value) { set_number(place, 4, value); }
  /// Read a number that has 16 bits in the standard form and 32 bits in the
  /// enhanced form.
  std::uint32_t value(HllapiPlace place) const { return number(place, enhanced_ ? 4 : 2); }
  void set_value(HllapiPlace place, std::uint32_t value) { set_number(place, enhanced_ ? 4 : 2, value); }
  /// Write a text and fill the remainder with blanks.
  void set_text(HllapiPlace place, std::string_view text, std::size_t size) {
    std::memset(at(place), ' ', size);
    std::memcpy(at(place), text.data(), std::min(text.size(), size));
  }
  /// Read a text that ends with a null or at the end of the data.
  /// @param length  The length of the data string.
  std::string text(HllapiPlace place, int length) const {
    const char* const start = reinterpret_cast<const char*>(at(place));
    const int space = std::max(length - (enhanced_ ? place.enhanced : place.standard) + 1, 0);
    return std::string(start, std::find(start, start + space, '\0'));
  }
  /// Set bytes to 0.
  void clear(HllapiPlace place, std::size_t size) { std::memset(at(place), 0, size); }

 private:
  std::uint8_t* at(HllapiPlace place) const { return data_ + (enhanced_ ? place.enhanced : place.standard) - 1; }
  std::uint32_t number(HllapiPlace place, int size) const {
    std::uint32_t out = 0;
    for (int i = 0; i < size; ++i) {
      out |= static_cast<std::uint32_t>(at(place)[i]) << (8 * i);
    }
    return out;
  }
  void set_number(HllapiPlace place, int size, std::uint32_t value) {
    for (int i = 0; i < size; ++i) {
      at(place)[i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  }

  std::uint8_t* data_;
  bool enhanced_;
};

}  // namespace openpcomm
