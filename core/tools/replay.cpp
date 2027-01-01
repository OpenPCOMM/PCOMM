// SPDX-License-Identifier: AGPL-3.0-only
// Gives host bytes and keys to a session and writes the screen. The
// format of the output is in docs/testing.md.
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <iostream>
#include <map>
#include <string>

#include "openpcomm/profile.h"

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

/// Write the screen and the data for the host.
void print_state(Session& session) {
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
  std::cout.flush();
}

/// Read bytes from hexadecimal digits.
Bytes from_hex(const std::string& text) {
  Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    out.push_back(static_cast<std::uint8_t>(std::stoi(text.substr(i, 2), nullptr, 16)));
  }
  return out;
}

/// Do one step from the input: "host HEX", "key NAME" or "type TEXT".
/// @return False if the step is not correct.
bool do_step(Session& session, const std::string& line) {
  const std::size_t space = line.find(' ');
  const std::string command = line.substr(0, space);
  const std::string argument = space == std::string::npos ? "" : line.substr(space + 1);
  if (command == "host") {
    session.receive(from_hex(argument), Session::Clock::now());
  } else if (command == "type") {
    for (const char c : argument) {
      session.type(static_cast<unsigned char>(c));
    }
  } else if (const auto key = key_from_name(argument); command == "key" && key) {
    session.key(*key);
  } else {
    return false;
  }
  return true;
}

}  // namespace

/// The arguments are pairs of a name and a value: --display, --model,
/// --codepage, --lu and --input. The input is host bytes, or steps in lines.
/// With steps, the program writes the screen after each step.
int main(int argc, char** argv) {
  std::map<std::string, std::string> arguments = {
      {"--display", "3270"}, {"--model", "2"}, {"--codepage", "37"}, {"--lu", ""}, {"--input", "bytes"}};
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!arguments.contains(argv[i])) {
      std::cerr << "error: the argument " << argv[i] << " is not known\n";
      return 2;
    }
    arguments[argv[i]] = argv[i + 1];
  }
  Profile profile;
  if (arguments["--display"] == "5250") {
    profile.type = SessionType::Display5250;
    profile.screen_size = Profile::sizes5250().at(arguments["--model"] == "5");
  } else {
    profile.screen_size = model_size(std::atoi(arguments["--model"].c_str()));
  }
  profile.code_page = std::atoi(arguments["--codepage"].c_str());
  profile.lu_names = arguments["--lu"];
  if (CodePage::find(profile.code_page) == nullptr) {
    std::cerr << "error: the code page is not known\n";
    return 2;
  }
  const auto session = profile.make_session();
  session->connected(Session::Clock::now());

  if (arguments["--input"] == "steps") {
    for (std::string line; std::getline(std::cin, line);) {
      if (!do_step(*session, line)) {
        std::cerr << "error: the step is not correct: " << line << '\n';
        return 2;
      }
      print_state(*session);
    }
    return 0;
  }
  const Bytes input{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
  session->receive(input, Session::Clock::now());
  print_state(*session);
}
