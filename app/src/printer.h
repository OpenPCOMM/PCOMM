// SPDX-License-Identifier: AGPL-3.0-only
// Prints pages on a printer of Windows. Only this file has the functions of
// Windows for printers.
#pragma once

#include <afxwin.h>

#include <memory>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/print_page.h"
#include "openpcomm/print_settings.h"

namespace openpcomm {

/// A printer that is ready for one job.
class WindowsPrinter {
 public:
  /// Return the names of the printers of this computer.
  static std::vector<CString> names();

  /// Prepare the printer of the settings.
  /// @param settings  The name of the printer and the direction of the paper.
  /// @return nullptr if Windows does not have the printer.
  static std::unique_ptr<WindowsPrinter> open(const PrintSettings& settings);
  /// Show the dialog of Windows, and prepare the printer that the user
  /// selects.
  /// @param settings  The settings that the dialog shows first.
  /// @param parent    The owner window.
  /// @return nullptr if the user stops.
  static std::unique_ptr<WindowsPrinter> ask(const PrintSettings& settings, CWnd* parent);

  /// Return the size of the paper in the printer.
  PaperSize paper() const;
  /// Print all pages.
  /// @param document  The pages.
  /// @param font      The name of a font with a fixed width.
  /// @param code_page The host code page, for the font of wide characters.
  /// @return False if there is an error.
  bool print(const PrintDocument& document, const CString& font, int code_page);

 private:
  WindowsPrinter() = default;

  CDC dc_;
};

/// Send data to a printer without a change. The printer driver does not use it.
/// @param settings  The name of the printer.
/// @param title     The name of the job.
/// @param data      The data, in the language of the printer.
/// @return False if there is an error.
bool send_to_printer(const PrintSettings& settings, const CString& title, const Bytes& data);

/// Return the file of a font of Windows for a PDF file.
/// @param name  The name of the font.
/// @return No bytes if the font is not a TrueType font.
Bytes font_file(const CString& name);

}  // namespace openpcomm
