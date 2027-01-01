// SPDX-License-Identifier: AGPL-3.0-only
// The lists of files that FTP hosts send.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace openpcomm {

/// A file or a folder of the host.
struct FtpEntry {
  std::string name = {};
  bool folder = false;
  std::optional<std::uint64_t> size = {};
  std::string time = {};  ///< The time as the host writes it, or yyyy-mm-dd hh:mm.

  bool operator==(const FtpEntry&) const = default;
};

/// Read the answer of the command MLSD (RFC 3659).
std::vector<FtpEntry> read_ftp_facts(const std::string& text);

/// Read the answer of the command LIST. It has no standard form. The function
/// knows the forms of UNIX, Windows, IBM i, and z/OS with data sets, members
/// and jobs. Each line of a different form is a name.
std::vector<FtpEntry> read_ftp_list(const std::string& text);

}  // namespace openpcomm
