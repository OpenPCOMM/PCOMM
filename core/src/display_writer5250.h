// SPDX-License-Identifier: AGPL-3.0-only
// The orders and the data of the command Write to Display.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "openpcomm/screen5250.h"
#include "openpcomm/terminal5250.h"
#include "reader5250.h"

namespace openpcomm {

/// Does the orders of one Write to Display command.
class DisplayWriter5250 {
 public:
  /// The order that selects where the cursor goes.
  enum class CursorOrder { None, Insert, Move };

  /// @param screen   The screen that changes.
  /// @param buttons  The programmed mouse buttons that change.
  /// @param on_lock  The function that locks the keyboard. The object calls
  ///                 it when the format table changes.
  DisplayWriter5250(Screen5250& screen, std::vector<MouseButton5250>& buttons, std::function<void()> on_lock)
      : screen_(screen), buttons_(buttons), on_lock_(std::move(on_lock)) {}

  /// Do the orders and write the data.
  /// @param in  The data after the control characters. The function stops
  ///            before the next command.
  void write(Reader5250& in);
  /// Return the last order for the cursor.
  CursorOrder cursor_order() const { return cursor_order_; }

 private:
  void order(std::uint8_t code, Reader5250& in);
  void set_address(Reader5250& in);
  void put(std::uint8_t code);
  void start_header(Reader5250& in);
  void repeat_to_address(Reader5250& in);
  void erase_to_address(Reader5250& in);
  void write_extended(Reader5250& in);
  void start_field(Reader5250& in);
  void add_input_field(InputField5250 field);
  void check_field(const InputField5250& field) const;
  void check_segment(const InputField5250& field, Segment5250 segment) const;
  void structured_field(ByteView field);
  void write_data(ByteView field);
  void program_buttons(ByteView field);

  Screen5250& screen_;
  std::vector<MouseButton5250>& buttons_;
  std::function<void()> on_lock_;
  int address_ = 0;                ///< The display address. -1 is the column before the first position.
  std::optional<int> next_field_;  ///< The address of a field that has no Set Buffer Address order.
  CursorOrder cursor_order_ = CursorOrder::None;
};

}  // namespace openpcomm
