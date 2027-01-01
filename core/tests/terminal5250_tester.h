// SPDX-License-Identifier: AGPL-3.0-only
// A 5250 terminal with short functions for the tests.
#pragma once

#include <string>
#include <vector>

#include "host_script.h"
#include "openpcomm/terminal5250.h"
#include "test.h"

namespace test {

/// A terminal for the tests.
struct Tester5250 {
  openpcomm::Terminal5250 terminal;
  openpcomm::Record5250 last;  ///< The last record that the terminal sent.

  explicit Tester5250(openpcomm::Terminal5250::Options options = {}) : terminal(options) { terminal.reset(); }

  /// Do a record and return the data of the answer.
  openpcomm::Bytes receive(const openpcomm::Bytes& data) {
    terminal.receive({openpcomm::Opcode5250::PutGet, 0, data});
    return reply();
  }
  /// Do a record in the notation of the scripts.
  openpcomm::Bytes host(const std::string& text) { return receive(bytes(text)); }
  /// Return the data of the next record for the host.
  openpcomm::Bytes reply() {
    last = terminal.take_output().value_or(openpcomm::Record5250{});
    return last.data;
  }
  /// Press a key and return the data that it sends.
  openpcomm::Bytes press(openpcomm::Key key) {
    terminal.key(key);
    return reply();
  }
  /// Type ASCII text.
  void type(const std::string& text) {
    for (const char c : text) {
      terminal.type(static_cast<unsigned char>(c));
    }
  }
  /// Use the mouse.
  openpcomm::Bytes mouse(int row, int column, openpcomm::MouseEvent::Action action = openpcomm::MouseEvent::Action::Press,
                         openpcomm::MouseEvent::Button button = openpcomm::MouseEvent::Button::Left, bool shift = false) {
    terminal.mouse({button, action, shift, terminal.screen().position_of(row, column)});
    return reply();
  }
  /// Return all cells.
  std::vector<openpcomm::DisplayCell> cells() const {
    std::vector<openpcomm::DisplayCell> out(static_cast<std::size_t>(terminal.screen().size()));
    terminal.screen().render(out);
    return out;
  }
  /// Return the characters of a part of the screen.
  std::string text(int row, int column, std::size_t length) const {
    return screen_text(terminal.screen(), row, column, length);
  }
  /// Return the row and the column of the cursor.
  std::string cursor() const {
    const openpcomm::Screen5250& screen = terminal.screen();
    return std::to_string(screen.cursor() / screen.columns() + 1) + "," +
           std::to_string(screen.cursor() % screen.columns() + 1);
  }
};

}  // namespace test
