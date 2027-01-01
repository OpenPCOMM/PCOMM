// SPDX-License-Identifier: AGPL-3.0-only
// The measurement of a function for the programs that compare algorithms.
#pragma once

#include <chrono>
#include <cstdio>

namespace openpcomm {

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

}  // namespace openpcomm
