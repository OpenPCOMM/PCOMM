// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the full program with a console and a host without hardware.
#include "program.h"

#include <filesystem>

#include "fake_console.h"
#include "files.h"
#include "test.h"

using namespace openpcomm;
using namespace openpcomm::dos;

namespace {

/// A program in an empty directory. The directory goes away at the end.
struct Desk {
  Desk() {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
  }
  ~Desk() { std::filesystem::remove_all(folder); }

  /// Let the program work until nothing changes.
  void run() {
    for (int i = 0; i < 5; ++i) {
      program.step(now);
    }
  }
  /// Write a profile.
  /// @return The path of the file.
  std::string profile(const std::string& name, const std::string& host) const {
    const std::string path = folder + "/" + name;
    write_file(path, "[Telnet3270]\r\nHostName=" + host + "\r\n");
    return path;
  }
  /// Open a menu and press the hot key of a line.
  void menu(std::uint16_t alt_key, char item) {
    console.press(alt_key, {.alt = true});
    console.type(std::string(1, item));
    run();
  }

  static constexpr std::uint16_t kSessionMenu = 0x1f00, kConnectionMenu = 0x2e00, kEnter = 0x1c0d, kTab = 0x0f09;

  std::string folder = (std::filesystem::temp_directory_path() / "openpcomm-dos-test").string();
  std::string problem;
  Program::Clock::time_point now = Program::Clock::now();
  test::FakeHost host;
  test::FakeConsole console;
  Program program{console,
                  {.make_link = [this](const Profile&) { return std::make_unique<test::FakeLink>(host); },
                   .network_problem = [this] { return problem; },
                   .folder = folder}};
};

}  // namespace

TEST(new_session_connects_and_saves) {
  Desk desk;
  desk.program.start();
  desk.run();
  CHECK(desk.console.shows("New session"));
  desk.console.press(Desk::kTab);
  desk.console.type("example");
  desk.console.press(Desk::kEnter);
  desk.host.output = "Hello from the host";
  desk.run();
  CHECK_EQ(desk.console.row(0).substr(0, 19), "Hello from the host");

  desk.menu(Desk::kSessionMenu, 's');
  desk.console.type("prod");
  desk.console.press(Desk::kEnter);
  desk.run();
  const auto text = read_file(desk.folder + "/prod.WS");
  CHECK(text && text->find("HostName=example") != std::string::npos);

  // No change after the save, thus only one question.
  desk.menu(Desk::kSessionMenu, 'x');
  CHECK(!desk.program.finished());
  desk.console.press(Desk::kEnter);
  desk.run();
  CHECK(desk.program.finished());
}

TEST(list_opens_a_profile) {
  Desk desk;
  desk.profile("ONE.WS", "one");
  desk.profile("TWO.WS", "two");
  desk.program.start();
  desk.run();
  CHECK(desk.console.shows("TWO.WS"));
  desk.host.error = "The host refused the connection.";
  desk.console.press(0x5000);
  desk.console.press(Desk::kEnter);
  desk.run();
  CHECK(desk.console.shows("A The host refused the connection. Trying again."));
  desk.problem = "There is no packet driver.";
  desk.console.press(' ');
  desk.run();
  CHECK(desk.console.shows("A There is no packet driver."));
}

TEST(two_sessions) {
  Desk desk;
  desk.program.open_profile(desk.profile("ONE.WS", "one"));
  desk.run();
  desk.host.output = "first";
  desk.run();
  desk.program.open_profile(desk.profile("TWO.WS", "two"));
  desk.run();
  CHECK_EQ(desk.console.row(24)[0], 'B');
  CHECK(!desk.console.shows("first"));
  desk.console.press(0x9400, {.control = true});
  desk.run();
  CHECK_EQ(desk.console.row(24)[0], 'A');
  CHECK(desk.console.shows("first"));
  desk.menu(Desk::kSessionMenu, 'c');
  CHECK_EQ(desk.console.row(24)[0], 'B');
}

TEST(keys_go_to_the_host) {
  Desk desk;
  desk.program.open_profile(desk.profile("ONE.WS", "one"));
  desk.run();
  desk.host.input.clear();
  desk.console.type("hi");
  desk.console.press(Desk::kEnter);
  desk.run();
  CHECK_EQ(desk.host.input, "hi\r\n");
}

TEST(profile_with_tls_does_not_open) {
  Desk desk;
  const std::string path = desk.folder + "/TLS.WS";
  write_file(path, "[Telnet3270]\r\nHostName=one\r\nSecurity=Y\r\n");
  desk.program.open_profile(path);
  desk.run();
  CHECK(desk.console.shows("The profile uses a secure connection (TLS)."));
  CHECK_EQ(desk.host.input, "");
}

TEST(settings_ask_to_save) {
  Desk desk;
  desk.program.open_profile(desk.profile("ONE.WS", "one"));
  desk.run();
  desk.menu(Desk::kConnectionMenu, 's');
  desk.console.press(Desk::kTab);
  desk.console.type("2");
  desk.console.press(Desk::kEnter);
  desk.run();
  desk.menu(Desk::kSessionMenu, 'c');
  CHECK(desk.console.shows("Session A has changes."));
  desk.console.press(Desk::kEnter);
  desk.run();
  CHECK(read_file(desk.folder + "/ONE.WS")->find("HostName=one2") != std::string::npos);
  CHECK(desk.console.shows("Press Alt for the menu."));
}

TEST(wide_screen_follows_the_cursor) {
  Desk desk;
  Profile profile;
  const auto session = profile.make_session();
  session->connected(desk.now);
  const std::string text(70, 'x');
  session->receive(Bytes(text.begin(), text.end()), desk.now);
  // A display with only 40 columns shows the part with the cursor.
  Surface surface(25, 40);
  TerminalPainter painter;
  const auto cursor = painter.draw(surface, *session, 'A', "", true);
  CHECK(cursor && cursor->column < 40);
  CHECK_EQ(static_cast<char>(surface.at(0, 0).character), 'x');
  CHECK_EQ(painter.position(0, cursor->column).value_or(-1), 70);
  CHECK(!painter.position(24, 0));
}
