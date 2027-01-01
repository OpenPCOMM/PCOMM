// SPDX-License-Identifier: AGPL-3.0-only
// The tables of the transfer program IND$FILE.
#pragma once

#include <cstdint>

namespace openpcomm::tables {

/// How IND$FILE changes the "ASCII" of a transfer to EBCDIC.
extern const std::uint8_t kIndAsciiToEbcdic[256];
/// How IND$FILE changes EBCDIC to the "ASCII" of a transfer.
extern const std::uint8_t kIndEbcdicToAscii[256];

/// The number of characters that the screen method uses.
inline constexpr int kCutCharacters = 77;

/// A part of the 256 bytes for the screen method.
struct CutTable {
  std::uint8_t selector;               ///< The character that selects this table.
  std::uint8_t bytes[kCutCharacters];  ///< The bytes. 0 has no character, but only in the third table it is a byte.
};

/// The four tables. The bytes of the first one are also the characters on the
/// screen for the same place in each table.
extern const CutTable kCutTables[4];

}  // namespace openpcomm::tables
