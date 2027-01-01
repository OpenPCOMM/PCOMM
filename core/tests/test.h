// SPDX-License-Identifier: AGPL-3.0-only
// A small test framework. Each TEST adds itself to the list that
// test_main.cpp runs.
#pragma once

#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace test {

/// One test: its name and its function.
struct Case {
  std::string name;
  std::function<void()> run;
};

/// Return the list of all tests in the program.
inline std::vector<Case>& cases() {
  static std::vector<Case> list;
  return list;
}

/// Return the number of failed checks.
inline int& failures() {
  static int count = 0;
  return count;
}

/// Adds a test to the list when the program starts.
struct Registration {
  Registration(const char* name, std::function<void()> run) { cases().push_back({name, std::move(run)}); }
};

/// Write a value to a failure message.
/// @param out    The stream of the message.
/// @param value  The value. A type without an output operator shows as "?".
template <typename T>
void print(std::ostream& out, const T& value) {
  if constexpr (requires { out << value; }) {
    out << value;
  } else if constexpr (requires { value.begin(); }) {
    for (const auto& item : value) {
      out << std::hex << +item << std::dec << ' ';
    }
  } else {
    out << '?';
  }
}

/// Compare two values and record a failure if they are different.
/// @param actual    The value that the code gave.
/// @param expected  The correct value.
/// @param text      The source text of the check.
/// @param file      The source file.
/// @param line      The source line.
template <typename A, typename E>
void equal(const A& actual, const E& expected, const char* text, const char* file, int line) {
  if (actual == expected) {
    return;
  }
  ++failures();
  std::ostringstream message;
  message << file << ':' << line << ": " << text << "\n    actual:   ";
  print(message, actual);
  message << "\n    expected: ";
  print(message, expected);
  std::cerr << message.str() << '\n';
}

}  // namespace test

#define TEST(name)                                           \
  static void name();                                        \
  static const test::Registration register_##name(#name, name); \
  static void name()

#define CHECK_EQ(actual, expected) \
  test::equal((actual), (expected), #actual " == " #expected, __FILE__, __LINE__)
#define CHECK(condition) test::equal(static_cast<bool>(condition), true, #condition, __FILE__, __LINE__)
