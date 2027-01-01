// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/profile.h"

#include "test.h"

using namespace openpcomm;

namespace {

// A profile with a comment and with settings that the program does not know.
const std::string kSample =
    "[Profile]\r\nID=WS\r\nVersion=9\r\n\r\n"
    "; A comment\r\n"
    "[Telnet3270]\r\nHostName=host.example\r\nHostPortNumber=992\r\nLUName=LU01\r\nSecurity=N\r\n\r\n"
    "[Communication]\r\nLink=telnet3270\r\nSession=3270\r\nAutoConnect=N\r\n"
    "[3270]\r\nScreenSize=32x80\r\nHostCodePage=037-U\r\nQueryReplyMode=Auto\r\n";

}  // namespace

TEST(profile_reads_a_file) {
  const IniFile file(kSample);
  const Profile profile = Profile::read(file);
  CHECK_EQ(profile.host, "host.example");
  CHECK_EQ(profile.port, 992);
  CHECK_EQ(profile.lu_names, "LU01");
  CHECK(!profile.auto_connect);
  CHECK((profile.screen_size == ScreenSize{32, 80}));
  CHECK_EQ(profile.code_page, 37);
  CHECK_EQ(Profile::problem(file), "");
}

TEST(profile_keeps_unknown_settings) {
  IniFile file(kSample);
  Profile profile = Profile::read(file);
  profile.write(file);
  CHECK_EQ(file.text(), kSample);
  profile.port = 23;
  profile.auto_reconnect = false;
  profile.write(file);
  std::string expected = kSample;
  expected.replace(expected.find("992"), 3, "23");
  expected.insert(expected.find("\r\n\r\n[Comm") + 2, "AutoReconnect=N\r\n");
  CHECK_EQ(file.text(), expected);
}

TEST(profile_writes_all_settings) {
  Profile profile;
  profile.host = "::1";
  profile.port = 3270;
  profile.auto_connect = profile.auto_reconnect = profile.tn3270e = false;
  profile.keep_alive = {KeepAlive::Method::TimingMark, std::chrono::seconds(30)};
  profile.lu_names = "A B,C";
  profile.screen_size = {62, 160};
  profile.code_page = 1140;
  Appearance& look = profile.appearance;
  look = {"Terminal", false, 20, look.colors, CursorShape::Block, false, RuleLines::Cross, false, false, {-5, 10, 700, 500}};
  look.colors[3] = 0x123456;
  IniFile file;
  profile.write(file);
  CHECK(Profile::read(IniFile(file.text())) == profile);
  CHECK((profile.session_options().lu_names == std::vector<std::string>{"A", "B", "C"}));
}

TEST(profile_refuses_bad_values) {
  const Profile profile = Profile::read(IniFile(
      "[telnet3270]\nhostport=1\nHostPortNumber=99999\n[3270]\nScreenSize=255x255\nHostCodePage=x\n"
      "[OpenPCOMM]\nCursor=9\nWindow=1,2\nColor0=zz\n"));
  CHECK(profile == Profile{});
  CHECK(!Profile::problem(IniFile("[Communication]\nLink=slan\n")).empty());
  CHECK(!Profile::problem(IniFile("[Communication]\nSession=5250\n")).empty());
  // The program must not send data without encryption if the user asked for it.
  CHECK(!Profile::problem(IniFile("[Telnet3270]\nSecurity=Y\n")).empty());
}

TEST(ini_file_reads_utf16) {
  const char bytes[] = "\xff\xfe[\0A\0]\0\n\0k\0=\0\xe9\0\n\0";
  CHECK_EQ(IniFile(std::string(bytes, sizeof bytes - 1)).get("a", "K", ""), "\xc3\xa9");
}

TEST(session_group) {
  const SessionGroup group{{"a.ws", "C:\\b c.ws"}};
  CHECK(SessionGroup::read(IniFile(group.to_file().text())).profiles == group.profiles);
}
