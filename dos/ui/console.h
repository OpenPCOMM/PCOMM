// SPDX-License-Identifier: AGPL-3.0-only
// The screen, the keyboard and the mouse that the program uses. The tests
// have a console without hardware.
#pragma once

#include <optional>

#include "colors.h"
#include "event.h"
#include "openpcomm/profile.h"
#include "surface.h"

namespace openpcomm::dos {

/// The place and the shape of the text cursor.
struct Cursor {
  int row = 0;
  int column = 0;
  CursorShape shape = CursorShape::Underline;
  bool operator==(const Cursor&) const = default;
};

/// The base class of each console. No function waits for the user.
class Console {
 public:
  virtual ~Console() = default;
  Console(const Console&) = delete;
  Console& operator=(const Console&) = delete;

  /// Return the picture to draw on. present() shows it.
  Surface& surface() { return surface_; }

  /// Select the text mode that is the best for a size. The mode can be
  /// larger, and also smaller if the display has no larger mode.
  virtual void select_size(int rows, int columns) = 0;
  /// Set the 16 colors.
  virtual void set_palette(const Palette& palette) = 0;
  /// Show the picture.
  /// @param cursor  The text cursor. No value hides it.
  virtual void present(std::optional<Cursor> cursor) = 0;
  /// Return the next event, if there is one.
  virtual std::optional<Event> next_event() = 0;
  /// Give the time to other programs, because there is no work.
  virtual void idle() = 0;
  /// Sound the alarm.
  virtual void alarm() = 0;

 protected:
  Console(int rows, int columns) : surface_(rows, columns) {}

 private:
  Surface surface_;
};

}  // namespace openpcomm::dos
