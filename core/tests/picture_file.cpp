// SPDX-License-Identifier: AGPL-3.0-only
// Each line of a file is one row of pixels: a number of pixels and their
// color, with a colon between them. A color is a hexadecimal number. The line
// "=N" repeats the row before N times.
#include "picture_file.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

namespace test {

namespace {

/// Return a hexadecimal number without zeros at the start.
std::string short_hex(std::uint32_t value) {
  char out[12];
  std::snprintf(out, sizeof out, "%x", static_cast<unsigned>(value));
  return out;
}

/// Return the content of a file for a picture.
std::string text_of(openpcomm::ScreenSize size, const std::function<std::uint32_t(int, int)>& color_at) {
  std::string out = std::to_string(size.columns) + " " + std::to_string(size.rows) + "\n";
  std::string last;
  int same = 0;
  const auto write_same = [&] {
    if (same > 0) {
      out += "=" + std::to_string(same) + "\n";
    }
    same = 0;
  };
  for (int y = 0; y < size.rows; ++y) {
    std::string line;
    for (int x = 0; x < size.columns;) {
      const std::uint32_t color = color_at(x, y);
      const int start = x;
      while (x < size.columns && color_at(x, y) == color) {
        ++x;
      }
      line += (line.empty() ? "" : " ") + std::to_string(x - start) + ":" + short_hex(color);
    }
    if (y > 0 && line == last) {
      ++same;
      continue;
    }
    write_same();
    out += line + "\n";
    last = line;
  }
  write_same();
  return out;
}

}  // namespace

std::string hex(int value, int bytes) {
  char out[12];
  std::snprintf(out, sizeof out, "%0*x", bytes * 2, static_cast<unsigned>(value) & ((1U << (bytes * 8)) - 1));
  return out;
}

bool matches_picture(openpcomm::ScreenSize size, const std::function<std::uint32_t(int, int)>& color,
                     const std::string& name) {
  std::ifstream in(std::string(OPENPCOMM_TEST_DATA) + "/pictures/" + name + ".txt");
  std::stringstream approved;
  approved << in.rdbuf();
  const std::string actual = text_of(size, color);
  if (in && approved.str() == actual) {
    return true;
  }
  std::ofstream(name + ".txt") << actual;
  std::cerr << "The picture " << name << " is different. See " << name << ".txt\n";
  return false;
}

}  // namespace test
