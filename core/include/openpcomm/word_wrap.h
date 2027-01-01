// SPDX-License-Identifier: AGPL-3.0-only
// The layout of a text in a field that keeps each word in one line.
#pragma once

#include <optional>
#include <span>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// Positions side by side in one row of the screen.
struct LineSpan {
  int start = 0;
  int length = 0;
};

/// Find a position for each character of a text. Words stay in one line if
/// this is possible. If it is not, the text fills each line.
/// @param text   The characters in EBCDIC, without nulls.
/// @param lines  The lines of the field.
/// @return One position for each character and one for the cursor after the
///         text. No value if the text is too long.
std::optional<std::vector<int>> lay_out_words(ByteView text, std::span<const LineSpan> lines);

}  // namespace openpcomm
