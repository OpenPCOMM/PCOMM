// SPDX-License-Identifier: AGPL-3.0-only
// Measures the work for one screen update. The loads are made in this file.
#include <chrono>
#include <cstdio>
#include <string>

#include "openpcomm/session3270.h"

using namespace openpcomm;

namespace {

/// Run a function many times and write the time for one run.
/// @param name      The name of the measurement.
/// @param function  The function to measure.
template <typename Function>
void measure(const char* name, Function function) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  long runs = 0;
  while (Clock::now() - start < std::chrono::milliseconds(300)) {
    for (int i = 0; i < 10; ++i, ++runs) {
      function();
    }
  }
  const std::chrono::duration<double, std::micro> time = Clock::now() - start;
  std::printf("%-48s %9.2f us\n", name, time.count() / static_cast<double>(runs));
}

/// Make an Erase/Write Alternate that fills the screen.
/// @param size          The number of positions.
/// @param field_length  The number of positions of each field, with its attribute.
Bytes full_screen(int size, int field_length) {
  Bytes out{0x7e, 0xc3, 0x11, 0x40, 0x40};
  for (int position = 0; position < size; ++position) {
    const int column = position % field_length;
    if (column == 0) {
      const auto attribute = static_cast<std::uint8_t>(position / field_length % 2 == 0 ? 0x60 : 0xc1);
      out.insert(out.end(), {0x29, 2, 0xc0, attribute, 0x42, 0xf5});
    } else {
      out.push_back(static_cast<std::uint8_t>(0xc1 + position % 9));
    }
  }
  return out;
}

/// Measure the parts of a screen update for one size.
void measure_screen(const char* name, ScreenSize size, int field_length) {
  std::printf("%s, a field has %d positions\n", name, field_length);
  Terminal3270 terminal({.alternate = size});
  const Bytes write = full_screen(size.rows * size.columns, field_length);
  measure("  write all cells", [&] { terminal.receive(write); });
  ScreenImage image;
  image.update(terminal);
  measure("  find the changed cells", [&] { image.update(terminal); });
  measure("  make the reply of Enter", [&] { terminal.active_screen().read_modified(); });
  measure("  Tab", [&] { terminal.active_screen().tab(); });
  measure("  Back Tab", [&] { terminal.active_screen().back_tab(); });
  terminal.active_screen().set_cursor(terminal.size() / 2 + 1);
  measure("  type one character", [&] {
    terminal.active_screen().set_cursor(terminal.size() / 2 + 1);
    terminal.active_screen().type(0xc1, true);
  });
}

}  // namespace

int main() {
  measure_screen("27x132", {27, 132}, 12);
  measure_screen("127x129", {127, 129}, 12);
  measure_screen("127x129", {127, 129}, 2);
  measure_screen("127x129", {127, 129}, 127 * 129);
}
