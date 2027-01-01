// SPDX-License-Identifier: AGPL-3.0-only
// The link from a display session to its printer session.
#pragma once

#include <optional>
#include <string>

#include "openpcomm/session.h"

namespace openpcomm {

/// The printer session that starts with a display session.
struct PrinterLink {
  std::string file;   ///< The profile of the printer session, or an empty text.
  bool close = true;  ///< The printer session closes with the display session.

  bool operator==(const PrinterLink&) const = default;
};

/// Finds the time when the printer session of a display can start. Before
/// that, the host has not told the name of the display.
class PrinterStart {
 public:
  /// Look at the state of the display. Call this after each change.
  /// @param info  The state of the session.
  /// @return The name of the display for the printer, if the printer must
  ///         start now. The name is empty if the host gave none.
  std::optional<std::string> update(const OperatorInfo& info);

 private:
  std::optional<std::string> name_;  ///< The name in the current connection.
};

}  // namespace openpcomm
