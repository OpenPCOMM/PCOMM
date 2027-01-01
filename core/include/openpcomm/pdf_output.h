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
  /// @param font       The content of a TrueType file. If the program cannot
  ///                   use it, the file uses Courier.
  /// @param code_page  The host code page. It selects the language of the
  ///                   Chinese, Japanese and Korean characters that the font
  ///                   does not have. The fonts of the reader show them.
  explicit PdfOutput(Bytes font, int code_page = 0) : font_(TrueTypeFont::read(std::move(font))), code_page_(code_page) {}

  std::string write(const PrintDocument& document) const override;

 private:
  std::optional<TrueTypeFont> font_;
  int code_page_ = 0;
};

}  // namespace openpcomm
