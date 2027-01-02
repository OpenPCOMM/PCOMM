// SPDX-License-Identifier: AGPL-3.0-only
// The rules of an administrator: functions that a user cannot use, and
// settings that a user cannot change.
#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openpcomm/action.h"
#include "openpcomm/profile.h"

namespace openpcomm {

/// The functions that an administrator can lock.
enum class Lock : std::uint8_t {
  None,              ///< A function that always operates.
  Profiles,          ///< Make, open and save profiles, and select their folder.
  Connection,        ///< The parameters and the security of the connection.
  Certificates,      ///< Permit a certificate that has a problem.
  Appearance,        ///< The font, the colors, the language and the bars.
  Keyboard,          ///< The setup of the keyboard and of the keypad.
  Mouse,             ///< The setup of the mouse and of the hotspots.
  Toolbar,           ///< The setup of the toolbar.
  Copy,              ///< Copy and cut text of the screen.
  Paste,             ///< Paste text into the screen.
  EditSettings,      ///< The setup of the edit functions.
  Transfer,          ///< Transfer files and tables.
  TransferSettings,  ///< The setup of the file transfer.
  RecordMacros,      ///< Record and change macros.
  PlayMacros,        ///< Play macros and scripts.
  Print,             ///< Print the screen.
  PrinterSettings,   ///< The setup of the printer and of the page.
  Programs,          ///< Select if other programs can use the session.
  Trace,             ///< Write the data of the connection to a file.
};
inline constexpr std::size_t kLockCount = 19;

/// Return the name of a lock in the policies.
std::string_view lock_name(Lock lock);
/// Return the lock for a command of the keyboard, or Lock::None.
Lock lock_of(Command command);

/// The policies of a computer or of a user.
///
/// The text form has the section [Locked], where each name of a lock can have
/// the value 1. Each section [Profile.NAME] has settings for the section
/// [NAME] of all profiles. The section [Program] has settings of the program.
class Policies {
 public:
  Policies() = default;
  explicit Policies(const IniFile& file);

  /// Return true if the user cannot use a function.
  bool locks(Lock lock) const { return locked_[static_cast<std::size_t>(lock)]; }
  /// Return the folder that has the profiles, or an empty text if the user
  /// can select it.
  const std::string& folder() const { return folder_; }
  /// Return the settings with the values of the administrator.
  /// @param profile  The settings of the user.
  Profile enforce(const Profile& profile) const;

 private:
  /// One setting for all profiles.
  struct Setting {
    std::string section;
    std::string key;
    std::string value;
  };

  std::bitset<kLockCount> locked_;
  std::vector<Setting> settings_;
  std::string folder_;
};

}  // namespace openpcomm
