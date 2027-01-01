// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ftp_settings.h"

#include "openpcomm/profile.h"
#include "test.h"

using namespace openpcomm;

TEST(ftp_settings_in_profile) {
  Profile profile;
  CHECK(Profile::read(IniFile("")).ftp == FtpSettings{});
  profile.ftp = {.host = "files.example", .port = 2021, .security = FtpSecurity::None, .user = "me",
                 .trusted_certificate = "ab", .folder = "C:\\work"};
  IniFile file;
  profile.ftp.write(file);
  CHECK_EQ(file.text(),
           "[OpenPCOMM.FTP]\r\nHost=files.example\r\nUser=me\r\nTrust=ab\r\nFolder=C:\\work\r\n"
           "Security=None\r\nPort=2021\r\n");
  CHECK(Profile::read(file).ftp == profile.ftp);
}

TEST(ftp_settings_usual_port) {
  CHECK_EQ(FtpSettings::read(IniFile("[OpenPCOMM.FTP]\r\nSecurity=Implicit\r\n")).port, 990);
  CHECK_EQ(FtpSettings::read(IniFile("[OpenPCOMM.FTP]\r\nSecurity=Implicit\r\nPort=70000\r\n")).port, 990);
  CHECK_EQ(FtpSettings::read(IniFile("[OpenPCOMM.FTP]\r\nPort=990\r\n")).port, 990);
}
