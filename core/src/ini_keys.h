// SPDX-License-Identifier: AGPL-3.0-only
// Tables of settings, and the functions that read and write them in a
// section of a profile.
#pragma once

#include <algorithm>
#include <charconv>
#include <iterator>
#include <span>
#include <string>

#include "openpcomm/ini_file.h"

namespace openpcomm {

/// A setting that is a number. It has a key in the file and two limits.
template <typename Owner>
struct NumberKey {
  const char* key;
  int Owner::*value;
  int low, high;
};
/// A setting that is Y or N.
template <typename Owner>
struct FlagKey {
  const char* key;
  bool Owner::*value;
  bool inverse = false;  ///< Y is the value false.
};

/// Reads the keys of one section.
struct Reader {
  const IniFile& file;
  const std::string& section;

  std::string text(const char* key, const std::string& usual) const { return file.get(section, key, usual); }

  /// Read the place of a name in a list.
  /// @return The value `usual` if the name is not in the list.
  template <typename Enum, std::size_t N>
  Enum name(const char* key, const char* const (&names)[N], Enum usual) const {
    const auto found = std::ranges::find(names, text(key, ""), [](const char* name) { return std::string(name); });
    return found == std::end(names) ? usual : static_cast<Enum>(found - std::begin(names));
  }
  /// Read numbers. A value that is not in its limits has no function.
  template <typename Owner>
  void read(std::span<const NumberKey<Owner>> keys, Owner& out) const {
    for (const auto& item : keys) {
      const std::string value = text(item.key, "");
      int number = 0;
      const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
      if (result.ec == std::errc{} && number >= item.low && number <= item.high) {
        out.*item.value = number;
      }
    }
  }
  /// Read Y or N values.
  template <typename Owner>
  void read(std::span<const FlagKey<Owner>> keys, Owner& out) const {
    for (const auto& item : keys) {
      if (const std::string value = text(item.key, ""); !value.empty()) {
        out.*item.value = (value[0] == 'Y' || value[0] == 'y' || value[0] == '1') != item.inverse;
      }
    }
  }
};

/// Writes the keys that changed to one section.
struct Writer {
  IniFile& file;
  const std::string& section;

  void text(const char* key, const std::string& value, const std::string& old) const {
    if (value != old) {
      file.set(section, key, value);
    }
  }
  template <typename Enum, std::size_t N>
  void name(const char* key, const char* const (&names)[N], Enum now, Enum old) const {
    text(key, names[static_cast<int>(now)], names[static_cast<int>(old)]);
  }
  template <typename Owner>
  void write(std::span<const NumberKey<Owner>> keys, const Owner& now, const Owner& old) const {
    for (const auto& item : keys) {
      text(item.key, std::to_string(now.*item.value), std::to_string(old.*item.value));
    }
  }
  template <typename Owner>
  void write(std::span<const FlagKey<Owner>> keys, const Owner& now, const Owner& old) const {
    for (const auto& item : keys) {
      text(item.key, now.*item.value != item.inverse ? "Y" : "N", old.*item.value != item.inverse ? "Y" : "N");
    }
  }
};

}  // namespace openpcomm
