// SPDX-License-Identifier: AGPL-3.0-only
// A 3270 terminal for tests.
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "host_script.h"
#include "openpcomm/terminal3270.h"

namespace test {

using namespace openpcomm;

/// A terminal with short functions for the tests.
struct Tester {
  Terminal3270 terminal;
  explicit Tester(Terminal3270::Options options = {}) : terminal(options) {}

  /// Do a command in the notation of the scripts.
  CommandResult host(const std::string& text) { return terminal.receive(bytes(text)); }
  /// Return the next record for the host.
  Bytes reply() { return terminal.take_output().value_or(Bytes{}); }
  /// Press a key and return the record that it sends.
  Bytes press(Key key) {
    terminal.key(key);
    return reply();
  }
  /// Type ASCII text.
  void type(const std::string& text) {
    for (const char c : text) {
      terminal.type(static_cast<unsigned char>(c));
    }
  }
  /// Return all cells.
  std::vector<DisplayCell> cells() const {
    std::vector<DisplayCell> out(terminal.size());
    terminal.render(out);
    return out;
  }
  /// Return the characters of a part of the screen.
  std::string text(int position, int length) const {
    std::string out;
    const auto all = cells();
    for (int i = position; i < position + length; ++i) {
      out += all[i].character < 0x80 ? static_cast<char>(all[i].character) : '?';
    }
    return out;
  }
};

/// Return Set Buffer Address for a position, in the notation of the scripts.
inline std::string at(int position) {
  char out[16];
  const Bytes address = Screen3270::encode_address(position, 1920);
  std::snprintf(out, sizeof out, "11 %02x %02x ", address[0], address[1]);
  return out;
}

}  // namespace test
