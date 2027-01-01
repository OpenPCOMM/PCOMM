// SPDX-License-Identifier: AGPL-3.0-only
// The symbols that a 3270 host loads into the terminal.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

/// The pixels of a symbol that the host loaded. A symbol with colors has a
/// different picture for blue, red and green.
struct LoadedSymbol {
  static constexpr int kWidth = 9, kHeight = 16;
  static constexpr int kPlanes = 3;

  /// The rows of each plane, from the top. The pixel at the right is bit 0.
  std::array<std::array<std::uint16_t, kHeight>, kPlanes> rows{};

  /// Return the color of a pixel: 0 for none, or the sum of 1 for blue, 2
  /// for red and 4 for green.
  int color_at(int column, int row) const {
    const int bit = kWidth - 1 - column;
    return (rows[0][row] >> bit & 1) | (rows[1][row] >> bit & 1) << 1 | (rows[2][row] >> bit & 1) << 2;
  }
  bool operator==(const LoadedSymbol&) const = default;
};

/// The stores for the symbol sets of a 3270 terminal. The host fills them
/// with the structured field Load Programmed Symbols.
class SymbolSets {
 public:
  /// One store.
  struct Store {
    static constexpr int kFirstCode = 0x41, kLastCode = 0xfe;
    static constexpr std::uint8_t kFree = 0xff;  ///< The ID of a store that is not in use.

    std::uint8_t number = 0;
    bool has_colors = false;    ///< True if each symbol has three planes.
    bool is_for_graphics = false;  ///< True if only the graphics can use the store.
    std::uint8_t id = kFree;    ///< The ID in the attributes of the host.
    bool shares_id = false;     ///< True if a different store can have the same ID.
    std::uint32_t version = 0;  ///< A new number after each change.
    std::vector<LoadedSymbol> symbols;  ///< Empty before the first load.

    /// Return a symbol, or nullptr if the code has none.
    const LoadedSymbol* find(std::uint8_t code) const {
      return code < kFirstCode || code > kLastCode || symbols.empty() ? nullptr : &symbols[code - kFirstCode];
    }
  };

  SymbolSets();

  /// Do Load Programmed Symbols.
  /// @param data  The data after the type of the structured field.
  /// @return BadCommand if the data is not correct. The symbols before the
  ///         error can be in the store.
  CommandResult load(ByteView data);
  /// Remove all symbols.
  void clear();

  /// Return the store with an ID, or nullptr if there is none.
  /// @param id            The ID that the host gave.
  /// @param for_graphics  True to include the stores for graphics.
  const Store* find(std::uint8_t id, bool for_graphics = false) const;
  /// Return all stores, for the query replies.
  const std::vector<Store>& stores() const { return stores_; }

  /// The data types that load() knows, as in the query reply: bit 0 is the
  /// highest bit, and bit N is for type N.
  static constexpr std::uint32_t kFormats = 0x74000000;

 private:
  struct Request;

  void store(Store& store, const Request& request, int code, const std::array<std::uint16_t, 16>& rows);

  std::vector<Store> stores_;
  std::uint32_t changes_ = 0;
};

}  // namespace openpcomm
