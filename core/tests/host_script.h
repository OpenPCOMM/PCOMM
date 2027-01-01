// SPDX-License-Identifier: AGPL-3.0-only
// A host that plays a script. The format of a script is in
// docs/testing.md.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "openpcomm/session3270.h"

namespace test {

/// Read bytes from the notation of the scripts.
/// @param text  Hexadecimal bytes, names such as IAC or DO, 'ASCII text' and
///              "EBCDIC text", with spaces between them.
/// @return No value if the text has an error.
std::optional<openpcomm::Bytes> parse_bytes(const std::string& text);

/// Return bytes from the notation of the scripts. An error gives no bytes
/// and a failure.
openpcomm::Bytes bytes(const std::string& text);

/// A script, as a list of steps.
struct HostScript {
  /// One line of the script.
  struct Step {
    int line = 0;
    std::string command;
    std::string argument;
  };
  std::string name;
  openpcomm::Session3270::Options options;
  std::vector<Step> steps;

  /// Read a script.
  /// @param path  The file.
  /// @return The script. It has no steps if the file has an error.
  static HostScript load(const std::string& path);

  /// Play the script and compare the answers of the session.
  /// @param byte_at_a_time  True to give each host byte in its own call.
  void play(bool byte_at_a_time) const;
};

}  // namespace test
