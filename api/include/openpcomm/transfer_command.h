// SPDX-License-Identifier: AGPL-3.0-only
// The command of a program that transfers a file of a 3270 host.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "openpcomm/ind_file.h"

namespace openpcomm {

/// The parts of the text for Send File and Receive File of EHLLAPI, for
/// example `c:\a.txt MY DATA A (ASCII CRLF`.
struct TransferCommand {
  std::string local;       ///< The file on this computer.
  std::string host;        ///< The name of the host file.
  IndFileOptions options;  ///< The host in it has no function. Without options, the data does not change.
  int timeout = 0;         ///< In seconds, or 0 if the text has none.
  std::optional<bool> clear;

  /// Read a command.
  /// @return No value if a name is missing.
  static std::optional<TransferCommand> parse(std::string_view text);
};

}  // namespace openpcomm
