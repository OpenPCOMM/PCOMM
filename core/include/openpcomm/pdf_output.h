// SPDX-License-Identifier: AGPL-3.0-only
// Writes printed pages as a PDF file.
#pragma once

#include <optional>

#include "openpcomm/print_page.h"
#include "openpcomm/true_type.h"

namespace openpcomm {

/// Writes the pages as a PDF file. The text stays text, thus a reader can
/// find and copy it.
class PdfOutput : public PrintOutput {
 public:
  /// Use the font Courier, which each PDF reader has. It has only the
  /// characters of Windows code page 1252. A question mark replaces the others.
  PdfOutput() = default;
  /// Put a font in the file.
  /// @param font  The content of a TrueType file. If the program cannot use
  ///              it, the file uses Courier.
  explicit PdfOutput(Bytes font) : font_(TrueTypeFont::read(std::move(font))) {}

  std::string write(const PrintDocument& document) const override;

 private:
  std::optional<TrueTypeFont> font_;
};

}  // namespace openpcomm
