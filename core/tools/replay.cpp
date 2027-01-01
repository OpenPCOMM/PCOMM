// SPDX-License-Identifier: AGPL-3.0-only
// Gives recorded host bytes to a 3270 session and writes the screen. The
// format of the output is in docs/testing.md.
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <iostream>
#include <map>
#include <string>

#include "openpcomm/session3270.h"

using namespace openpcomm;

namespace {

/// Write a character as UTF-8.
void print_character(char32_t c) {
  const auto put = [](char32_t byte) { std::cout.put(static_cast<char>(byte)); };
  if (c < 0x80) {
    put(c);
  } else if (c < 0x800) {
    put(0xc0 | c >> 6);
    put(0x80 | (c & 0x3f));
  } else {
    put(0xe0 | c >> 12);
    put(0x80 | (c >> 6 & 0x3f));
    put(0x80 | (c & 0x3f));
  }
}

}  // namespace

/// The arguments are pairs of a name and a value: --model, --codepage and --lu.
/// The host bytes come from the standard input.
int main(int argc, char** argv) {
  std::map<std::string, std::string> arguments = {{"--model", "2"}, {"--codepage", "37"}, {"--lu", ""}};
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!arguments.contains(argv[i])) {
      std::cerr << "error: the argument " << argv[i] << " is not known\n";
      return 2;
    }
    arguments[argv[i]] = argv[i + 1];
  }
  Session3270::Options options;
  options.terminal.alternate = model_size(std::atoi(arguments["--model"].c_str()));
  options.terminal.codepage = CodePage::find(std::atoi(arguments["--codepage"].c_str()));
  if (options.terminal.codepage == nullptr) {
    std::cerr << "error: the code page is not known\n";
    return 2;
  }
  if (!arguments["--lu"].empty()) {
    options.lu_names.push_back(arguments["--lu"]);
  }
  const Bytes input{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};

  Session3270 session(options);
  const auto now = Session::Clock::now();
  session.connected(now);
  session.receive(input, now);

  const Screen& screen = session.screen();
  std::cout << "size " << screen.rows() << ' ' << screen.columns() << "\ncursor " << session.info().row << ' '
            << session.info().column << "\noutput";
  for (const std::uint8_t byte : session.take_output()) {
    std::printf(" %02x", byte);
  }
  std::fflush(stdout);
  std::vector<DisplayCell> cells(screen.size());
  screen.render(cells);
  for (int i = 0; i < screen.size(); ++i) {
    if (i % screen.columns() == 0) {
      std::cout << '\n';
    }
    print_character(cells[i].character);
  }
  std::cout << '\n';
}
