// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/launch.h"
#include "openpcomm/window_views.h"
#include "test.h"

using namespace openpcomm;

TEST(launch_options) {
  const LaunchCommand command =
      LaunchCommand::parse(split_command_line("/S=C \"C:\\My Hosts\\a.ws\" /V=morning \"/M=log on\" /i /Q"));
  CHECK_EQ(command.paths.size(), 1u);
  CHECK_EQ(command.paths[0], "C:\\My Hosts\\a.ws");
  CHECK_EQ(command.letter, 'C');
  CHECK_EQ(command.view, "morning");
  CHECK_EQ(command.macro, "log on");
  CHECK(command.show == LaunchShow::Icon);
  // A second start of the program sends the text to the first one.
  CHECK(LaunchCommand::parse(split_command_line(command.text())) == command);
}

TEST(launch_paths_are_not_options) {
  // A full path of Linux starts with a slash.
  const LaunchCommand command = LaunchCommand::parse({"/home/a.ws", "/s/b.ws", "/P=c.ws", "-h"});
  CHECK_EQ(command.paths.size(), 3u);
  CHECK_EQ(command.paths[2], "c.ws");
  CHECK(command.show == LaunchShow::Hidden);
  CHECK(LaunchCommand::parse(split_command_line(command.text())) == command);
}

TEST(launch_stops_sessions) {
  CHECK_EQ(LaunchCommand::parse({"/stop=b"}).stop, 'b');
  CHECK(!LaunchCommand::parse({"/stop=b"}).stop_all);
  const LaunchCommand all = LaunchCommand::parse({"/STOP=all"});
  CHECK(all.stop_all);
  CHECK_EQ(all.text(), "/stop=all");
}

TEST(batch_file) {
  const BatchFile file = BatchFile::parse(
      "This text is a remark.\r\n\r\n"
      "C:\\dir\\PCSWS.EXE C:\\AppData\\LAN1.WS /V=myview\r\n"
      "\"C:\\Program Files\\Emulator\\pcsws.exe\" \"C:\\My Data\\LAN2.ws\" /S=b /M=start\r\n"
      "C:\\Program Files\\Emulator\\PCSWS.EXE /Q C:\\My Data\\LAN3.ws /H\r\n"
      "PCOMSTRT.EXE /P=x:\\AppData\\my.WS\r\n"
      "C:\\APPL\\MYAPP.EXE /x \"a b\"");
  CHECK_EQ(file.items.size(), 5u);
  CHECK_EQ(file.items[0].sessions.paths[0], "C:\\AppData\\LAN1.WS");
  CHECK_EQ(file.items[0].sessions.view, "myview");
  CHECK_EQ(file.items[1].sessions.paths[0], "C:\\My Data\\LAN2.ws");
  CHECK_EQ(file.items[1].sessions.letter, 'b');
  CHECK_EQ(file.items[1].sessions.macro, "start");
  CHECK_EQ(file.items[2].sessions.paths[0], "C:\\My Data\\LAN3.ws");
  CHECK(file.items[2].sessions.show == LaunchShow::Hidden);
  CHECK_EQ(file.items[3].sessions.paths[0], "x:\\AppData\\my.WS");
  CHECK(file.items[4].sessions.paths.empty());
  CHECK_EQ(file.items[4].command, "C:\\APPL\\MYAPP.EXE /x \"a b\"");
}

TEST(window_views) {
  WindowViews views;
  CHECK(views.set({"Morning", {{'A', {10, 20, 640, 480}, WindowState::Show::Normal, "Courier New", true, 16},
                               {'a', {-5, 0, 300, 200}, WindowState::Show::Maximized, "", false, 12}}}));
  CHECK(views.set({"Night", {}}));
  const WindowViews again = WindowViews::read(IniFile(views.to_file().text()));
  CHECK(again.all() == views.all());
  CHECK(again.find("MORNING") != nullptr);
  // The same name replaces the view.
  CHECK(views.set({"night", {{.letter = 'B'}}}));
  CHECK_EQ(views.all().size(), 2u);
  CHECK_EQ(views.find("Night")->windows.size(), 1u);
  views.remove("morning");
  CHECK(views.find("Morning") == nullptr);
  for (int i = 0; views.all().size() < WindowViews::kMax; ++i) {
    CHECK(views.set({"View " + std::to_string(i), {}}));
  }
  CHECK(!views.set({"One more", {}}));
}

TEST(window_views_ignore_bad_lines) {
  const WindowViews views = WindowViews::read(
      IniFile("[View1]\nName=X\nSession1=1 2 3\nSession0=1 2 3 4 0 1 16 A\nSession2=1 2 3 4 9 1 16 A\nSession3=1 2 3 4 0 0 16 A B\n"));
  CHECK_EQ(views.all()[0].windows.size(), 1u);
  CHECK_EQ(views.all()[0].windows[0].font, "A B");
}

TEST(launch_expands_variables_in_a_path) {
  const auto find = [](const std::string& name) -> std::optional<std::string> {
    return name == "MAPS" ? std::optional<std::string>("C:\\maps") : std::nullopt;
  };
  CHECK_EQ(expand_variables("%MAPS%\\a.kmp", find), std::string("C:\\maps\\a.kmp"));
  CHECK_EQ(expand_variables("x%NONE%MAPS%y", find), std::string("x%NONEC:\\mapsy"));
  CHECK_EQ(expand_variables("100%.kmp", find), std::string("100%.kmp"));
  CHECK_EQ(expand_variables("", find), std::string());
}

