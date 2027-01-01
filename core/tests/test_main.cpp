// SPDX-License-Identifier: AGPL-3.0-only
#include <exception>

#include "test.h"

/// Run the tests.
/// @param argc  The number of arguments.
/// @param argv  Argument 1 is optional. Only tests with this text in the name run.
/// @return 0 if all of the checks pass.
int main(int argc, char** argv) {
  const std::string filter = argc > 1 ? argv[1] : "";
  int count = 0;
  for (const test::Case& item : test::cases()) {
    if (item.name.find(filter) == std::string::npos) {
      continue;
    }
    const int before = test::failures();
    try {
      item.run();
    } catch (const std::exception& error) {
      ++test::failures();
      std::cerr << item.name << ": exception: " << error.what() << '\n';
    }
    if (test::failures() != before) {
      std::cerr << "FAILED " << item.name << '\n';
    }
    ++count;
  }
  std::cout << count << " tests, " << test::failures() << " failed checks\n";
  return test::failures() == 0 && count > 0 ? 0 : 1;
}
