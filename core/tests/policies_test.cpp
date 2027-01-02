// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/policies.h"

#include <fstream>
#include <iterator>

#include "test.h"

using namespace openpcomm;

TEST(policies_lock_functions) {
  const Policies policies(IniFile("[Locked]\r\ncopy=1\r\nPaste=0\r\nTrace=1\r\nOther=1\r\n[Program]\r\nFolder=C:\\Hosts\r\n"));
  CHECK(policies.locks(Lock::Copy));
  CHECK(!policies.locks(Lock::Paste));
  CHECK(policies.locks(Lock::Trace));
  CHECK(!policies.locks(Lock::None));
  CHECK_EQ(policies.folder(), "C:\\Hosts");
  CHECK(!Policies().locks(Lock::Copy));
}

TEST(policies_have_a_name_for_each_lock) {
  for (std::size_t i = 1; i < kLockCount; ++i) {
    const std::string name(lock_name(static_cast<Lock>(i)));
    CHECK(!name.empty());
    const Policies policies(IniFile("[Locked]\n" + name + "=1\n"));
    for (std::size_t k = 0; k < kLockCount; ++k) {
      CHECK_EQ(policies.locks(static_cast<Lock>(k)), k == i);
    }
  }
}

TEST(policies_lock_commands_of_the_keyboard) {
  CHECK(lock_of(Command::Cut) == Lock::Copy);
  CHECK(lock_of(Command::PrintScreen) == Lock::Print);
  CHECK(lock_of(Command::StopMacro) == Lock::None);
}

TEST(policies_force_settings) {
  const Policies policies(IniFile("[profile.Telnet3270]\r\nSecurity=Y\r\n[Profile.OpenPCOMM]\r\nPermitPrograms=N\r\n"));
  Profile profile;
  profile.host = "host.example";
  profile.sign_on.user = "USER";
  profile.sign_on.password = "secret";
  profile.display_lu = "LU01";
  const Profile forced = policies.enforce(profile);
  CHECK(forced.tls.secure());
  CHECK(!forced.permits_programs);
  CHECK_EQ(forced.host, "host.example");
  CHECK_EQ(forced.display_lu, "LU01");
  CHECK_EQ(forced.sign_on.password, "secret");
  // The values of the administrator do not change again.
  CHECK(policies.enforce(forced) == forced);
  // The section for a 3270 host has no effect on a 5250 display.
  profile.type = SessionType::Display5250;
  CHECK(!policies.enforce(profile).tls.secure());
}

// The function writes the settings to a file and reads them again. That must
// not change a setting of the user.
TEST(policies_keep_the_other_settings) {
  const Policies policies(IniFile("[Profile.Other]\r\nKey=Value\r\n"));
  for (const SessionType type : {SessionType::Display3270, SessionType::Display5250, SessionType::DisplayVt,
                                 SessionType::Printer3270, SessionType::Printer5250}) {
    Profile profile;
    profile.type = type;
    profile.host = "host.example";
    profile.port = 992;
    profile.auto_connect = false;
    profile.appearance.font_height = 20;
    profile.appearance.automatic_font = false;
    profile.appearance.colors[3] = 0x123456;
    profile.appearance.window = {1, 2, 300, 400};
    profile.edit.keep_mark = true;
    profile.keyboard.file = "mine.kmp";
    profile.pointer.keypad_file = "mine.pmp";
    profile.start_macro = "start";
    CHECK(policies.enforce(profile) == profile);
  }
}

TEST(policies_cannot_change_the_type) {
  const Policies policies(IniFile("[Profile.Communication]\r\nLink=telnet5250\r\nSession=5250\r\n"));
  CHECK(policies.enforce(Profile()).type == SessionType::Display3270);
}

TEST(policies_have_a_template_for_each_lock) {
  std::ifstream in(OPENPCOMM_POLICIES "/openpcomm.admx");
  const std::string text{std::istreambuf_iterator<char>(in), {}};
  for (std::size_t i = 1; i < kLockCount; ++i) {
    const std::string name(lock_name(static_cast<Lock>(i)));
    CHECK(text.find("key=\"Software\\Policies\\OpenPCOMM\\Locked\" valueName=\"" + name + "\"") != std::string::npos);
  }
}
