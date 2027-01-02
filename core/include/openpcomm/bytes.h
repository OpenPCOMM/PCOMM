// SPDX-License-Identifier: AGPL-3.0-only
// The types for data that comes from a host or goes to a host.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace openpcomm {

using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

/// Add data to the end of a byte list.
/// @param out   The list that changes.
/// @param data  The bytes to add.
inline void append(Bytes& out, ByteView data) { out.insert(out.end(), data.begin(), data.end()); }

/// Add a 16-bit number to the end of a byte list, high byte first.
/// @param out    The list that changes.
/// @param value  The number.
inline void append16(Bytes& out, int value) {
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

/// Add a 32-bit number to the end of a byte list, high byte first.
/// @param out    The list that changes.
/// @param value  The number.
inline void append32(Bytes& out, std::uint32_t value) {
  append16(out, static_cast<int>(value >> 16));
  append16(out, static_cast<int>(value & 0xffff));
}

/// Read a 16-bit number, high byte first.
/// @param data  The bytes.
/// @param at    The position of the high byte. Two bytes must be there.
inline int read16(ByteView data, std::size_t at) { return data[at] << 8 | data[at + 1]; }

/// Read a 32-bit number, high byte first.
/// @param data  The bytes.
/// @param at    The position of the high byte. Four bytes must be there.
inline std::uint32_t read32(ByteView data, std::size_t at) {
  return static_cast<std::uint32_t>(read16(data, at)) << 16 | static_cast<std::uint32_t>(read16(data, at + 2));
}

}  // namespace openpcomm
