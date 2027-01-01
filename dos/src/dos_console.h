// SPDX-License-Identifier: AGPL-3.0-only
// The screen, the keyboard and the mouse of a PC with a VGA display.
#pragma once

#include <chrono>
#include <deque>
#include <vector>

#include "console.h"
#include "modifier_watch.h"
#include "text_mode.h"

namespace openpcomm::dos {

/// Uses the BIOS for the keyboard and the modes, the mouse driver (INT 33h),
/// and the video memory for the text.
class DosConsole : public Console {
 public:
  DosConsole();
  ~DosConsole() override;

  /// Return true if the computer has a VGA display with color.
  static bool has_vga();

  void select_size(int rows, int columns) override;
  void set_palette(const Palette& palette) override;
  void present(std::optional<Cursor> cursor) override;
  std::optional<Event> next_event() override;
  void idle() override;
  void alarm() override;

 private:
  void find_modes();
  void set_mode(const TextMode& mode);
  void write_palette();
  void write_cursor();
  void read_keyboard();
  void read_mouse();
  void read_buttons();
  void move_pointer(int row, int column);
  void update_cells();

  std::vector<TextMode> modes_;
  const TextMode* mode_ = nullptr;
  Palette palette_{};
  std::vector<TextCell> shown_;  ///< The cells in the video memory.
  std::optional<Cursor> cursor_;
  std::deque<Event> events_;
  ModifierWatch modifiers_;

  /// The place of a click, to find a double click.
  struct Click {
    std::chrono::steady_clock::time_point time{};
    int row = -1;
    int column = -1;
  };
  bool has_mouse_ = false;
  int pointer_ = -1;  ///< The cell of the mouse pointer, or -1 if it is hidden.
  int mouse_cell_ = -1;
  unsigned last_tick_ = 0;
  Click last_click_;
  unsigned alarm_end_ = 0;
  bool alarm_on_ = false;
};

}  // namespace openpcomm::dos
