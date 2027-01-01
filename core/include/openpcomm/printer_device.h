// SPDX-License-Identifier: AGPL-3.0-only
// The saved settings of a 5250 printer device.
#pragma once

#include <span>

#include "openpcomm/ini_file.h"
#include "openpcomm/tn5250e.h"

namespace openpcomm {

/// A paper that the host can select in a printer.
struct PaperSource {
  const char* name;   ///< The name on the host.
  std::uint8_t code;  ///< The index from RFC 4777, section 8.
  bool sheet;         ///< The paper can be in a drawer.
  bool envelope;      ///< The paper can be in the envelope hopper.

  /// Return all papers.
  static std::span<const PaperSource> all();
};

/// Return the settings of a new printer device. They are for a printer that
/// gets SCS data.
PrinterDevice default_printer_device();
/// Read the settings of a printer device from the section [5250] of a profile.
PrinterDevice read_printer_device(const IniFile& file);
/// Write the settings that are different from the ones in the file.
void write_printer_device(const PrinterDevice& device, IniFile& file);
/// Return the settings to send to the host. Without Host Print Transform, the
/// host does not use the settings for the model.
PrinterDevice used_printer_device(const PrinterDevice& device);

}  // namespace openpcomm
