// SPDX-License-Identifier: AGPL-3.0-only
// Reads 5250 data from the host and reports errors in it.
#pragma once

#include <cstddef>
#include <cstdint>

#include "ds5250.h"
#include "openpcomm/bytes.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// An error in the data from the host. The terminal catches it and sends the
/// code to the host.
struct DataStreamError {
  std::uint32_t sense;  ///< A value from ds5250::sense.
};

/// Stop the work on a command if a rule of the data stream is not true.
/// @param correct  False for an error.
/// @param sense    The code for the host.
inline void require(bool correct, std::uint32_t sense) {
  if (!correct) {
    throw DataStreamError{sense};
  }
}

/// Reads a byte list from its start to its end.
class Reader5250 {
 public:
  explicit Reader5250(ByteView data) : data_(data) {}

  bool at_end() const { return at_ == data_.size(); }
  /// Return true if the next byte has a value.
  bool next_is(std::uint8_t byte) const { return !at_end() && data_[at_] == byte; }
  /// Return the next byte and stay before it. Data must be there.
  std::uint8_t peek() const { return data_[at_]; }
  /// Return the next byte.
  std::uint8_t byte() { return take(1)[0]; }
  /// Return the next 16-bit number.
  int number16() { return read16(take(2), 0); }
  /// Return the next bytes.
  /// @param count  The number of bytes.
  /// @param sense  The error if the data ends before.
  ByteView take(std::size_t count, std::uint32_t sense = ds5250::sense::kDataEnded) {
    require(data_.size() - at_ >= count, sense);
    at_ += count;
    return data_.subspan(at_ - count, count);
  }
  /// Return the remainder.
  ByteView rest() { return take(data_.size() - at_); }

  /// Return a structured field. Its first two bytes are the length.
  ByteView structured_field() {
    constexpr int kHeader = 4;
    require(data_.size() - at_ >= 2, ds5250::sense::kDataEnded);
    const int length = read16(data_, at_);
    require(length >= kHeader, ds5250::sense::kBadFieldLength);
    return take(static_cast<std::size_t>(length));
  }
  /// Return a minor structure. Its first byte is the length, and its second
  /// byte is the type.
  ByteView minor_structure() {
    const int length = peek();
    require(length >= 2, ds5250::sense::kBadMinorLength);
    return take(static_cast<std::size_t>(length), ds5250::sense::kBadMinorLength);
  }

 private:
  ByteView data_;
  std::size_t at_ = 0;
};

/// Read a row and a column.
/// @param in    The data.
/// @param size  The size of the screen.
/// @return The position, from 0.
inline int read_position(Reader5250& in, ScreenSize size) {
  const int row = in.byte(), column = in.byte();
  require(row >= 1 && row <= size.rows && column >= 1 && column <= size.columns, ds5250::sense::kBadAddress);
  return (row - 1) * size.columns + column - 1;
}

/// Return a byte of a structure, or 0 if the structure ends before it.
/// @param data    The structure.
/// @param number  The number of the byte, from 1, as in the manuals.
inline std::uint8_t optional_byte(ByteView data, std::size_t number) {
  return number <= data.size() ? data[number - 1] : 0;
}

/// Read a 32-bit number of a structure.
/// @param data    The structure.
/// @param number  The number of its first byte, from 1.
inline std::uint32_t read32(ByteView data, std::size_t number) {
  return static_cast<std::uint32_t>(read16(data, number - 1)) << 16 |
         static_cast<std::uint32_t>(read16(data, number + 1));
}

/// Select the attribute for the type of display from two bytes that are side
/// by side: monochrome, then color.
/// @param data      The structure.
/// @param number    The number of the first byte, from 1.
/// @param color     True for a color display.
/// @param fallback  The attribute if the byte has no attribute.
inline std::uint8_t attribute_or(ByteView data, std::size_t number, bool color, std::uint8_t fallback) {
  const std::uint8_t byte = optional_byte(data, number + color);
  return ds5250::is_attribute(byte) ? byte : fallback;
}

}  // namespace openpcomm
