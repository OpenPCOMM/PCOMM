// SPDX-License-Identifier: AGPL-3.0-only
// Saves and restores objects with one function for both directions.
#pragma once

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// A byte list that objects write to or read from. An object gives each of
/// its values to the archive in the same order for the two directions.
/// After an error, each value is 0 and ok() is false.
class Archive {
 public:
  /// Make an archive that saves.
  Archive() = default;
  /// Make an archive that restores.
  /// @param data  The saved bytes. They must live longer than the archive.
  explicit Archive(ByteView data) : in_(data), loading_(true) {}

  bool loading() const { return loading_; }
  bool ok() const { return ok_; }
  /// Tell the archive that a restored value is not correct.
  void fail() { ok_ = false; }
  /// Return true if all saved bytes were read.
  bool at_end() const { return at_ == in_.size(); }
  /// Return the saved bytes.
  Bytes take() { return std::move(out_); }

  /// Save or restore a number, a flag or an enumeration.
  template <typename T>
    requires std::is_integral_v<T> || std::is_enum_v<T>
  void value(T& item) {
    std::uint64_t bits = loading_ ? 0 : static_cast<std::uint64_t>(item);
    for (std::size_t i = 0; i < sizeof(T); ++i) {
      if (loading_) {
        bits |= static_cast<std::uint64_t>(read()) << (8 * i);
      } else {
        out_.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
      }
    }
    if (loading_) {
      if constexpr (std::is_same_v<T, bool>) {
        item = bits != 0;
      } else {
        item = static_cast<T>(bits);
      }
    }
  }

  /// Save or restore a number that must be in a range.
  /// @param item  The number.
  /// @param low   The smallest correct value.
  /// @param high  The largest correct value.
  void range(int& item, int low, int high) {
    value(item);
    if (loading_ && (item < low || item > high)) {
      fail();
      item = low;
    }
  }

  /// Save or restore a list.
  /// @param list  The list.
  /// @param each  The function that saves or restores one item.
  template <typename T, typename Each>
  void list(std::vector<T>& list, Each each) {
    constexpr int kMaxItems = 65535;
    int count = static_cast<int>(list.size());
    range(count, 0, kMaxItems);
    if (loading_) {
      list.clear();
    }
    for (int i = 0; i < count && ok_; ++i) {
      if (loading_) {
        list.emplace_back();
      }
      each(list[i]);
    }
  }
  /// Save or restore a list of numbers.
  template <typename T>
  void list(std::vector<T>& items) {
    list(items, [this](T& item) { value(item); });
  }

  /// Save or restore a text.
  void text(std::string& item) { block(item); }
  /// Save or restore bytes.
  void bytes(Bytes& item) { block(item); }

  /// Save or restore one byte of each cell. Groups of the same byte use
  /// only two bytes.
  /// @param count  The number of cells.
  /// @param get    Returns the byte of a cell.
  /// @param set    Changes the byte of a cell.
  template <typename Get, typename Set>
  void plane(int count, Get get, Set set) {
    constexpr int kMaxRun = 255;
    for (int at = 0; at < count && ok_;) {
      std::uint8_t byte = 0, length = 0;
      if (!loading_) {
        byte = get(at);
        while (length < kMaxRun && at + length < count && get(at + length) == byte) {
          ++length;
        }
      }
      value(length);
      value(byte);
      if (length == 0 || at + length > count) {
        fail();
        return;
      }
      for (int i = 0; loading_ && i < length; ++i) {
        set(at + i, byte);
      }
      at += length;
    }
  }

 private:
  /// Save or restore a list of bytes that can have any size.
  template <typename T>
  void block(T& item) {
    std::uint32_t count = static_cast<std::uint32_t>(item.size());
    value(count);
    if (!loading_) {
      out_.insert(out_.end(), item.begin(), item.end());
    } else if (ok_ && count <= in_.size() - at_) {
      const auto start = in_.begin() + static_cast<std::ptrdiff_t>(at_);
      item.assign(start, start + static_cast<std::ptrdiff_t>(count));
      at_ += count;
    } else {
      fail();
    }
  }
  std::uint8_t read() {
    if (at_ >= in_.size()) {
      ok_ = false;
    }
    return ok_ ? in_[at_++] : 0;
  }

  ByteView in_;
  std::size_t at_ = 0;
  Bytes out_;
  bool loading_ = false;
  bool ok_ = true;
};

}  // namespace openpcomm
