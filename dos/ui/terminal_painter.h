// SPDX-License-Identifier: AGPL-3.0-only
// Draws the screen of a session in text mode.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "colors.h"
#include "console.h"
#include "openpcomm/session.h"

namespace openpcomm::dos {

/// Draws one session and its operator information area (OIA). If the display
/// has fewer rows or columns than the session, the picture follows the
/// cursor.
class TerminalPainter {
 public:
  /// Use the settings of a session. The next picture is a new one.
  void set_appearance(const Appearance& appearance);
  /// Return the palette for the display.
  const Palette& palette() const { return colors_.palette(); }

  /// Draw the session. The OIA is on the last row.
  /// @param surface     The picture of the display.
  /// @param session     The session.
  /// @param letter      The short name of the session.
  /// @param status      A text about the connection. It replaces the OIA.
  /// @param show_blink  False while the blinking characters are not visible.
  /// @return The place of the cursor.
  std::optional<Cursor> draw(Surface& surface, const Session& session, char letter, const std::string& status,
                             bool show_blink);

  /// Return the screen position for a cell of the display.
  /// @return No value if the cell is not in the screen of the session.
  std::optional<int> position(int row, int column) const;
  /// Return true if the last picture had blinking characters.
  bool has_blink() const { return has_blink_; }

 private:
  void clear() {
    image_.clear();
    cells_.clear();
  }
  void convert(const Screen& screen, bool show_blink);
  TextCell cell(const DisplayCell& source, bool show_blink);

  ScreenImage image_;
  std::vector<TextCell> cells_;  ///< The full screen of the session as text.
  bool blink_shown_ = true;
  ColorMap colors_;
  CursorShape cursor_ = CursorShape::Underline;
  int visible_rows_ = 0;
  int visible_columns_ = 0;
  int first_row_ = 0;
  int first_column_ = 0;
  bool has_blink_ = false;
};

}  // namespace openpcomm::dos
