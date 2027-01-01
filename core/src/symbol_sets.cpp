// SPDX-License-Identifier: AGPL-3.0-only
// The format is in the 3270 Data Stream Programmer's Reference (GA23-0059),
// "Load Programmed Symbols". The number and the types of the stores are from
// the description of the 3179 G terminal (GA18-2261).
#include "openpcomm/symbol_sets.h"

#include <algorithm>
#include <bit>
#include <optional>

namespace openpcomm {

namespace {

using Rows = std::array<std::uint16_t, LoadedSymbol::kHeight>;
constexpr int kWidth = LoadedSymbol::kWidth, kHeight = LoadedSymbol::kHeight;
/// The size of a symbol in the data types 1 and 2.
constexpr int kSliceBytes = 18;

/// The data types of the symbols.
enum class Format { Slices = 1, CompressedSlices = 2, Rows = 3, Columns = 5 };

/// Reads single bits.
class BitReader {
 public:
  explicit BitReader(ByteView data) : data_(data) {}

  /// Return the next bits as a number.
  /// @param count  The number of bits, up to 8.
  /// @return No value after the end of the data.
  std::optional<int> read(int count) {
    if (at_ + count > data_.size() * 8) {
      return std::nullopt;
    }
    int out = 0;
    for (; count > 0; --count, ++at_) {
      out = out << 1 | (data_[at_ / 8] >> (7 - at_ % 8) & 1);
    }
    return out;
  }

 private:
  ByteView data_;
  std::size_t at_ = 0;
};

/// Change the data of type 2 to type 1. Each symbol has 36 groups of 4 bits.
/// A group is not in the data if it is the same as its reference.
/// @return No value if the data is not correct.
std::optional<Bytes> decompress(ByteView data) {
  constexpr int kGroups = kSliceBytes * 2, kGroupsInPair = 4;
  BitReader bits(data);
  Bytes out;
  while (true) {
    // The start of a symbol is 0, 10, 110 or 1110. 1111 is the end.
    int ones = 0;
    while (ones < 4) {
      const auto bit = bits.read(1);
      if (!bit) {
        return std::nullopt;
      }
      if (*bit == 0) {
        break;
      }
      ++ones;
    }
    if (ones == 4) {
      return out;
    }
    if (ones == 3) {
      out.insert(out.end(), kSliceBytes, 0);
      continue;
    }
    std::array<std::uint8_t, kGroups> groups{};
    // The reference is zero, or the same group one or two slices before.
    const auto reference = [&](int at) -> int {
      const int distance = ones * 2;
      return ones == 0 ? 0 : at >= distance ? groups[at - distance] : ones == 1 ? 0 : 0x0f;
    };
    for (int pair = 0; pair < kGroups; pair += kGroupsInPair) {
      const auto pair_changed = bits.read(1);
      if (!pair_changed) {
        return std::nullopt;
      }
      for (int at = pair; at < pair + kGroupsInPair; ++at) {
        const auto changed = *pair_changed ? bits.read(1) : 0;
        const auto value = changed && *changed ? bits.read(4) : changed ? std::optional(reference(at)) : std::nullopt;
        if (!value) {
          return std::nullopt;
        }
        groups[at] = static_cast<std::uint8_t>(*value);
      }
    }
    for (int i = 0; i < kGroups; i += 2) {
      out.push_back(static_cast<std::uint8_t>(groups[i] << 4 | groups[i + 1]));
    }
  }
}

/// Change a symbol of type 1 to rows. The first two bytes are the column at
/// the left, and each other byte is the remainder of one row.
Rows rows_from_slices(ByteView data) {
  Rows out{};
  for (int row = 0; row < kHeight; ++row) {
    const int first = data[row / 8] >> (7 - row % 8) & 1;
    out[row] = static_cast<std::uint16_t>(first << 8 | data[2 + row]);
  }
  return out;
}

/// Change a symbol of type 3 or 5 to rows.
/// @param data     The bits of the symbol.
/// @param width    The number of pixels in a row.
/// @param height   The number of rows.
/// @param columns  True if the columns come one after the other.
Rows rows_from_bits(ByteView data, int width, int height, bool columns) {
  Rows out{};
  for (int bit = 0; bit < width * height; ++bit) {
    if ((data[bit / 8] >> (7 - bit % 8) & 1) != 0) {
      const int column = columns ? bit / height : bit % width;
      const int row = columns ? bit % height : bit / width;
      out[row] |= static_cast<std::uint16_t>(1 << (kWidth - 1 - column));
    }
  }
  return out;
}

/// Return the position after the self-defining parameters.
/// @param at  The position of the first one.
std::size_t skip_parameters(ByteView data, std::size_t at) {
  constexpr std::uint8_t kEndLength = 0x02, kEnd = 0xff;
  while (at + 1 < data.size()) {
    if (data[at] == kEndLength && data[at + 1] == kEnd) {
      return at + 2;
    }
    at += std::max<std::size_t>(data[at], 1);
  }
  return data.size();
}

}  // namespace

/// The parameters of Load Programmed Symbols.
struct SymbolSets::Request {
  bool clear = false;
  int format = 0;
  std::uint8_t id = 0;
  int first = 0;
  std::uint8_t number = 0;
  bool shares_id = false;
  int width = kWidth;
  int height = kHeight;
  std::uint8_t color = 0;  ///< 0 for all planes, the bit of a plane, or a color attribute.
  int last = 0;            ///< 0 if the host does not give the last code.
  ByteView data;           ///< The pixels.

  /// Read the parameters.
  /// @return No value if they are not correct.
  static std::optional<Request> parse(ByteView data);
};

std::optional<SymbolSets::Request> SymbolSets::Request::parse(ByteView data) {
  constexpr std::uint8_t kExtended = 0x80, kClear = 0x40, kFormat = 0x1f;
  constexpr std::uint8_t kSharesId = 0x10, kHasParameters = 0x01;
  constexpr std::size_t kBasicSize = 4;
  if (data.size() < kBasicSize) {
    return std::nullopt;
  }
  Request out;
  out.clear = (data[0] & kClear) != 0;
  out.format = data[0] & kFormat;
  out.id = data[1];
  out.first = data[2];
  out.number = data[3];
  std::size_t at = kBasicSize;
  if ((data[0] & kExtended) != 0) {
    const ByteView extended = data.subspan(at);
    if (extended.empty() || extended[0] == 0 || extended[0] > extended.size()) {
      return std::nullopt;
    }
    const auto value = [&](std::size_t i) -> std::uint8_t { return i < extended[0] ? extended[i] : 0; };
    out.shares_id = (value(1) & kSharesId) != 0;
    out.width = value(2) != 0 ? value(2) : kWidth;
    out.height = value(3) != 0 ? value(3) : kHeight;
    const bool two_byte_codes = value(4) != 0;
    out.color = value(5);
    out.last = value(7);
    at += extended[0];
    if ((value(1) & kHasParameters) != 0) {
      at = skip_parameters(data, at);
    }
    if (two_byte_codes) {
      return std::nullopt;
    }
  }
  out.data = data.subspan(at);

  const bool is_sliced = out.format == static_cast<int>(Format::Slices) ||
                         out.format == static_cast<int>(Format::CompressedSlices);
  const bool knows_format = is_sliced || out.format == static_cast<int>(Format::Rows) ||
                            out.format == static_cast<int>(Format::Columns);
  const bool fits = is_sliced ? out.width == kWidth && out.height == kHeight
                              : out.width <= kWidth && out.height <= kHeight;
  const bool valid_id = (out.id >= 0x40 && out.id <= 0xef) || out.id == Store::kFree;
  const bool valid_codes = out.first >= Store::kFirstCode && out.first <= Store::kLastCode &&
                           (out.last == 0 || out.last >= out.first);
  return knows_format && fits && valid_id && valid_codes ? std::optional(out) : std::nullopt;
}

SymbolSets::SymbolSets() {
  // PSA to PSF. The last three have colors. The graphics have four more.
  for (std::uint8_t number = 2; number <= 11; ++number) {
    Store& store = stores_.emplace_back();
    store.number = number;
    store.has_colors = number >= 5;
    store.is_for_graphics = number >= 8;
  }
}

void SymbolSets::clear() { *this = SymbolSets(); }

const SymbolSets::Store* SymbolSets::find(std::uint8_t id, bool for_graphics) const {
  if (id == Store::kFree) {
    return nullptr;
  }
  const auto found = std::ranges::find_if(
      stores_, [&](const Store& store) { return store.id == id && (for_graphics || !store.is_for_graphics); });
  return found == stores_.end() ? nullptr : &*found;
}

CommandResult SymbolSets::load(ByteView data) {
  const auto request = Request::parse(data);
  if (!request) {
    return CommandResult::BadCommand;
  }
  const auto store = std::ranges::find(stores_, request->number, &Store::number);
  if (store == stores_.end()) {
    return CommandResult::BadCommand;
  }
  const bool is_plane = std::has_single_bit(request->color) && request->color <= 4;
  const bool is_color = request->color >= 0xf1 && request->color <= 0xf7;
  if (request->color != 0 && (!store->has_colors || !(is_plane || is_color))) {
    return CommandResult::BadCommand;
  }

  Bytes decompressed;
  ByteView pixels = request->data;
  const bool is_compressed = request->format == static_cast<int>(Format::CompressedSlices);
  if (is_compressed && !pixels.empty()) {
    auto plain = decompress(pixels);
    if (!plain) {
      return CommandResult::BadCommand;
    }
    decompressed = std::move(*plain);
    pixels = decompressed;
  }
  const bool is_sliced = is_compressed || request->format == static_cast<int>(Format::Slices);
  const std::size_t symbol_size =
      is_sliced ? kSliceBytes : static_cast<std::size_t>(request->width * request->height + 7) / 8;
  const std::size_t count = pixels.size() / symbol_size;
  if (request->last != 0 && count > static_cast<std::size_t>(request->last - request->first + 1)) {
    return CommandResult::BadCommand;
  }

  // The ID goes away from its old store.
  if (request->id != Store::kFree) {
    for (Store& other : stores_) {
      if (&other != &*store && other.id == request->id && !(request->shares_id && other.shares_id)) {
        other.id = Store::kFree;
        other.version = ++changes_;
      }
    }
  }
  store->id = request->id;
  store->shares_id = request->shares_id;
  store->version = ++changes_;
  constexpr std::size_t kCodes = Store::kLastCode - Store::kFirstCode + 1;
  if (request->clear || store->symbols.empty()) {
    store->symbols.assign(kCodes, LoadedSymbol{});
  }

  const std::size_t room = static_cast<std::size_t>(Store::kLastCode - request->first + 1);
  for (std::size_t i = 0; i < std::min(count, room); ++i) {
    const ByteView symbol = pixels.subspan(i * symbol_size, symbol_size);
    const bool columns = request->format == static_cast<int>(Format::Columns);
    this->store(*store, *request, request->first + static_cast<int>(i),
                is_sliced ? rows_from_slices(symbol) : rows_from_bits(symbol, request->width, request->height, columns));
  }
  return count > room || pixels.size() % symbol_size != 0 ? CommandResult::BadCommand : CommandResult::Done;
}

/// Put one symbol into a store.
/// @param store    The store.
/// @param request  The parameters. They give the planes to change.
/// @param code     The code of the symbol.
/// @param rows     The pixels.
void SymbolSets::store(Store& store, const Request& request, int code, const Rows& rows) {
  LoadedSymbol& symbol = store.symbols[code - Store::kFirstCode];
  const int planes = request.color == 0 ? 7 : request.color & 7;
  for (int plane = 0; plane < LoadedSymbol::kPlanes; ++plane) {
    if ((planes >> plane & 1) != 0) {
      symbol.rows[plane] = rows;
    } else if (request.color >= 0xf0) {
      // A color gives the content of all planes.
      symbol.rows[plane] = {};
    }
  }
}

}  // namespace openpcomm
