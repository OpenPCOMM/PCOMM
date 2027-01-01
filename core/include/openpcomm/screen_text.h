// SPDX-License-Identifier: AGPL-3.0-only
// A simple text screen for the time before a host starts to send 3270 data.
#pragma once

#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// A text screen that moves up at the end. It knows the control codes of
/// the Telnet network virtual terminal (RFC 854) and removes ANSI escape
/// sequences.
class ScreenText : public Screen {
 public:
  /// @param rows     The number of rows.
  /// @param columns  The number of columns.
  ScreenText(int rows, int columns);

  /// Clear the screen.
  void clear();
  /// Show text from the host.
  /// @param text  ISO 8859-1 characters and control codes.
  void write(ByteView text);

  void render(std::span<DisplayCell> cells) const override;

 private:
  /// The position in an ANSI escape sequence.
  enum class Parse { Text, Escape, Sequence };

  void line_feed();
  void put(std::uint8_t byte);

  std::vector<std::uint8_t> characters_;
  Parse parse_ = Parse::Text;
  bool wrap_pending_ = false;
};

}  // namespace openpcomm
