// SPDX-License-Identifier: AGPL-3.0-only
// A console and a link without hardware, for the tests.
#pragma once

#include <cstring>
#include <deque>
#include <string>

#include "console.h"
#include "openpcomm/link.h"

namespace test {

/// A console that keeps the picture and gets its events from the test.
class FakeConsole : public openpcomm::dos::Console {
 public:
  FakeConsole() : Console(25, 80) {}

  void select_size(int rows, int columns) override {
    if (surface().rows() != rows || surface().columns() != columns) {
      surface().resize(rows, columns);
    }
  }
  void set_palette(const openpcomm::dos::Palette&) override {}
  void present(std::optional<openpcomm::dos::Cursor> place) override { cursor = place; }
  std::optional<openpcomm::dos::Event> next_event() override {
    if (events.empty()) {
      return std::nullopt;
    }
    const auto event = events.front();
    events.pop_front();
    return event;
  }
  void idle() override {}
  void alarm() override { ++alarms; }

  /// Press a key.
  /// @param code       The code of the BIOS.
  /// @param modifiers  The keys that are down.
  void press(std::uint16_t code, openpcomm::dos::Modifiers modifiers = {}) {
    events.emplace_back(openpcomm::dos::KeyPress::from_bios(code, modifiers));
  }
  /// Type text. The scan code is not important for characters.
  void type(const std::string& text) {
    for (const char character : text) {
      press(static_cast<std::uint8_t>(character));
    }
  }
  /// Return the text of a row.
  std::string row(int number) {
    std::string out;
    for (int column = 0; column < surface().columns(); ++column) {
      out += static_cast<char>(surface().at(number, column).character);
    }
    return out;
  }
  /// Return true if a text is on the screen.
  bool shows(const std::string& text) {
    for (int i = 0; i < surface().rows(); ++i) {
      if (row(i).find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  }

  std::deque<openpcomm::dos::Event> events;
  std::optional<openpcomm::dos::Cursor> cursor;
  int alarms = 0;
};

/// The host of a FakeLink.
struct FakeHost {
  std::string output;  ///< The bytes that the host sends next.
  std::string input;   ///< The bytes from the program.
  std::string error;   ///< The cause to refuse the connection.
};

/// A connection to a FakeHost. It opens immediately.
class FakeLink : public openpcomm::Link {
 public:
  explicit FakeLink(FakeHost& host) : host_(host) {}

  void open() override {
    using openpcomm::LinkState;
    set_state(host_.error.empty() ? LinkState::Open : LinkState::Failed, host_.error);
  }
  void close() override { set_state(openpcomm::LinkState::Closed); }
  std::vector<std::uint8_t> poll() override {
    const std::string data = std::exchange(host_.output, "");
    return {data.begin(), data.end()};
  }
  void send(std::span<const std::uint8_t> data) override { host_.input.append(data.begin(), data.end()); }

 private:
  FakeHost& host_;
};

}  // namespace test
