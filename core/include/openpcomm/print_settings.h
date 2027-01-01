// SPDX-License-Identifier: AGPL-3.0-only
// Where and how a session prints.
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "openpcomm/host_pages.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/print_layout.h"

namespace openpcomm {

/// A size of paper with its name.
struct Paper {
  const char* name;
  PaperSize size;

  /// Return the sizes that the user can select.
  static std::span<const Paper> all();
  /// Return the size with a name, or the size Letter.
  static PaperSize find(const std::string& name);
  /// Return the name of a size, or an empty text.
  static std::string name_of(PaperSize size);
};

/// The settings for the output of a session.
struct PrintSettings {
  /// Where the pages go.
  enum class Target : std::uint8_t { Printer, Pdf, Text };

  Target target = Target::Printer;
  std::string printer;  ///< The name of the printer, or an empty text for the default printer.
  std::string file;     ///< The path of the output file, or an empty text to ask for it.
  /// The path of a printer definition file, or an empty text. With a file, the
  /// printer gets the codes of the file, and Windows makes no pages.
  std::string definition;
  bool append = false;  ///< Add each job to the end of the text file. Else each job has its own file.
  bool ask = false;     ///< Show the dialog of Windows before each job.
  PageSetup page;
  // These settings are for a picture of the screen.
  int divisor = 1;      ///< The picture is 1/1 to 1/4 as wide as the paper.
  bool on_white = true; ///< Print the black background as white paper.

  /// The largest divisor of a picture.
  static constexpr int kMaxDivisor = 4;

  bool operator==(const PrintSettings&) const = default;

  /// Read the settings from a section of a profile.
  /// @param file     The profile.
  /// @param section  The name of the section.
  static PrintSettings read(const IniFile& file, const std::string& section);
  /// Write the settings that are different from the ones in the file.
  void write(IniFile& file, const std::string& section) const;
};

/// Read the settings for the print jobs of a host from the section [printers]
/// of a profile.
HostPrintOptions read_host_print(const IniFile& file);
/// Write the settings for the print jobs of a host that are different from
/// the ones in the file.
void write_host_print(const HostPrintOptions& options, IniFile& file);

}  // namespace openpcomm
