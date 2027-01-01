// SPDX-License-Identifier: AGPL-3.0-only
// The data of the DDE conversations. Numbers have their low byte first, and
// there are no bytes between the items of a structure.
#pragma once

#include <algorithm>
#include <cstdio>
#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// Reads the items of a structure. After the end, each number is 0.
class DdeReader {
 public:
  /// @param old  True for a 16-bit program, which has shorter numbers.
  explicit DdeReader(ByteView data, bool old = false) : rest_(data), old_(old) {}

  int word() { return static_cast<int>(number(2)); }
  int byte() { return static_cast<int>(number(1)); }
  /// Read a handle or a long number.
  std::uint32_t wide() { return number(old_ ? 2 : 4); }
  /// Read a BOOL.
  bool flag() { return number(old_ ? 2 : 4) != 0; }
  /// Read the text before a null, or before the end.
  std::string text() { return std::string(rest_.begin(), std::ranges::find(rest_, 0)); }
  /// Read a text that has a fixed size in the structure.
  std::string text(std::size_t size) {
    std::string out = text();
    out.resize(std::min(out.size(), size));
    skip(size);
    return out;
  }
  void skip(std::size_t size) {
    good_ = good_ && size <= rest_.size();
    rest_ = rest_.subspan(std::min(size, rest_.size()));
  }
  ByteView rest() const { return rest_; }
  /// Return false if the data was too short.
  bool good() const { return good_; }

 private:
  std::uint32_t number(std::size_t size) {
    std::uint32_t out = 0;
    for (std::size_t i = 0; i < std::min(size, rest_.size()); ++i) {
      out |= static_cast<std::uint32_t>(rest_[i]) << (8 * i);
    }
    skip(size);
    return out;
  }

  ByteView rest_;
  bool old_;
  bool good_ = true;
};

/// Makes the data of an answer.
class DdeWriter {
 public:
  DdeWriter& byte(int value) { return out_.push_back(static_cast<std::uint8_t>(value)), *this; }
  DdeWriter& word(int value) { return byte(value & 0xff).byte(value >> 8 & 0xff); }
  /// Write a handle.
  /// @param old  True for a 16-bit program.
  DdeWriter& wide(std::uint32_t value, bool old) {
    word(static_cast<int>(value & 0xffff));
    return old ? *this : word(static_cast<int>(value >> 16));
  }
  /// Write a number with four digits.
  DdeWriter& digits(int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%04d", std::clamp(value, 0, 9999));
    return raw(text);
  }
  DdeWriter& tab() { return byte('\t'); }
  /// Write a text without its end.
  DdeWriter& raw(std::string_view text) { return out_.insert(out_.end(), text.begin(), text.end()), *this; }
  /// Write a text and a null.
  DdeWriter& text(std::string_view text) { return raw(text).byte(0); }
  Bytes take() { return std::move(out_); }

 private:
  Bytes out_;
};

}  // namespace openpcomm
