// SPDX-License-Identifier: AGPL-3.0-only
// A host that plays a script. The format of a script is in
// docs/testing.md.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/printer_session.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"

namespace test {

/// Read bytes from the notation of the scripts.
/// @param text  Hexadecimal numbers of one or more bytes, names such as IAC or DO, 'ASCII text' and
///              "EBCDIC text", with spaces between them.
/// @return No value if the text has an error.
std::optional<openpcomm::Bytes> parse_bytes(const std::string& text);
/// Return bytes in the notation of the scripts.
std::string words(openpcomm::ByteView data);

/// Return bytes from the notation of the scripts. An error gives no bytes
/// and a failure.
openpcomm::Bytes bytes(const std::string& text);

/// Return the characters on a part of the screen, as UTF-8.
/// @param row     The row, from 1.
/// @param column  The column, from 1.
/// @param length  The number of positions.
std::string screen_text(const openpcomm::Screen& screen, int row, int column, std::size_t length);

/// A script, as a list of steps.
struct HostScript {
  /// One line of the script.
  struct Step {
    int line = 0;
    std::string command;
    std::string argument;
  };
  std::string name;
  bool is_5250 = false;
  bool is_printer = false;
  openpcomm::Session3270::Options options3270;
  openpcomm::Session5250::Options options5250;
  openpcomm::PrinterSession3270::Options options_printer;
  openpcomm::PrinterSession5250::Options options_printer5250;
  std::vector<Step> steps;

  /// Read a script.
  /// @param path  The file.
  /// @return The script. It has no steps if the file has an error.
  static HostScript load(const std::string& path);

  /// Make the session that the script is for.
  std::unique_ptr<openpcomm::Session> make_session() const;

  /// Play the script and compare the answers of the session.
  /// @param byte_at_a_time  True to give each host byte in its own call.
  void play(bool byte_at_a_time) const;

 private:
  /// Read a line that changes the options.
  /// @return False if the line is a step.
  bool read_option(const Step& step);
};

}  // namespace test
