// SPDX-License-Identifier: AGPL-3.0-only
// Printer definition files: a text file with the control codes of a printer.
// The format is in the chapters "Building a Printer Definition Table" of the
// Personal Communications Administrator's Guide and Reference.
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"
#include "openpcomm/print_page.h"

namespace openpcomm {

/// The control codes and the characters of one printer.
class PrinterDefinition {
 public:
  /// Read a file.
  /// @param text  The content of the file.
  /// @param host  The host code page, for the characters with an EBCDIC
  ///              number. It must live longer than the object.
  explicit PrinterDefinition(const std::string& text, const CodePage& host = *CodePage::find(37));

  /// Return the first error of the file with its line, or an empty text.
  const std::string& problem() const { return problem_; }
  /// Return true if the printer has a control code.
  /// @param field  The name of the field in the file.
  bool has(const std::string& field) const;
  /// Return the bytes of a control code, or no bytes if the printer does not
  /// have it.
  /// @param field  The name of the field in the file.
  /// @param value  The number for the parameter of the code.
  Bytes code(const std::string& field, int value = 0) const;
  /// Return a number from the file.
  /// @param usual  The value if the file has no number.
  int number(const std::string& field, int usual) const;
  /// Return a word from the file, for example YES.
  std::string word(const std::string& field) const;
  /// Return the sizes for which the printer has a code.
  /// @param end  The end of the field names, for example _LINES_PER_INCH. The
  ///             size comes before it: SET_8_LINES_PER_INCH.
  /// @return The size in 1/1440 inch, and the name of the field.
  std::map<int, std::string> sizes(const std::string& end) const;
  /// Return true if the printer has sheets of paper. Such a printer has a code
  /// for landscape. The others have continuous forms.
  bool has_sheets() const { return has("SET_LANDSCAPELEFT_ORIENT"); }
  /// Return the bytes for a character.
  const Bytes& character(char32_t character) const;

 private:
  /// A part of a control code.
  struct Part {
    /// How a part becomes bytes. All kinds after Byte use the parameter.
    enum class Kind : std::uint8_t { Byte, Value, HighLow, LowHigh, Decimal } kind;
    std::uint8_t byte;
  };
  using Parts = std::vector<Part>;

  void read_line(std::string line, int number);
  void read_field(const std::string& name, const std::string& text, int number);
  bool read_parts(const std::string& text, Parts& out);
  void fail(int line, const std::string& cause);

  const CodePage& host_;
  std::string problem_;
  std::map<std::string, Parts> macros_;
  std::map<std::string, std::string> fields_;
  std::map<std::string, Parts> codes_;
  std::unordered_map<char32_t, Bytes> characters_;
  Bytes unknown_{'?'};  ///< The bytes for a character that the printer does not have.
};

/// Writes the pages in the language of the printer. The sizes of the
/// characters become the nearest ones that the printer has. Pictures are not
/// in the data.
class DefinitionOutput : public PrintOutput {
 public:
  /// @param definition  The printer. It must live longer than the object.
  /// @param landscape   True if the long side of the paper is at the top.
  explicit DefinitionOutput(const PrinterDefinition& definition, bool landscape = false)
      : definition_(definition), landscape_(landscape) {}

  std::string write(const PrintDocument& document) const override;

 private:
  const PrinterDefinition& definition_;
  bool landscape_;
};

}  // namespace openpcomm
