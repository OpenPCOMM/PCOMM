// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/policies.h"

#include <array>

#include "openpcomm/ascii.h"

namespace openpcomm {

std::string_view lock_name(Lock lock) {
  static constexpr std::array<std::string_view, kLockCount> kNames = {
      "",      "Profiles",     "Connection", "Certificates",     "Appearance",   "Keyboard",   "Mouse", "Toolbar",         "Copy",
      "Paste", "EditSettings", "Transfer",   "TransferSettings", "RecordMacros", "PlayMacros", "Print", "PrinterSettings", "Programs",
      "Trace"};
  return kNames[static_cast<std::size_t>(lock)];
}

Lock lock_of(Command command) {
  switch (command) {
    case Command::Copy:
    case Command::CopyAppend:
    case Command::CopyLink:
    case Command::Cut: return Lock::Copy;
    case Command::Paste:
    case Command::PasteNext: return Lock::Paste;
    case Command::CursorShape:
    case Command::CursorBlink:
    case Command::RuleLines:
    case Command::MenuBar: return Lock::Appearance;
    case Command::PrintScreen: return Lock::Print;
    case Command::RecordMacro: return Lock::RecordMacros;
    case Command::PlayMacro: return Lock::PlayMacros;
    default: return Lock::None;
  }
}

Policies::Policies(const IniFile& file) : folder_(file.get("Program", "Folder", "")) {
  for (std::size_t i = 1; i < kLockCount; ++i) {
    const std::string value = file.get("Locked", std::string(lock_name(static_cast<Lock>(i))), "");
    locked_[i] = !value.empty() && value != "0";
  }
  constexpr std::string_view kPrefix = "Profile.";
  for (const std::string& section : file.sections()) {
    if (!ascii::same(section.substr(0, kPrefix.size()), std::string(kPrefix))) {
      continue;
    }
    for (const auto& [key, value] : file.entries(section)) {
      settings_.push_back({section.substr(kPrefix.size()), key, value});
    }
  }
}

Profile Policies::enforce(const Profile& profile) const {
  if (settings_.empty()) {
    return profile;
  }
  IniFile file;
  profile.write(file);
  for (const Setting& setting : settings_) {
    file.set(setting.section, setting.key, setting.value);
  }
  Profile out = Profile::read(file);
  // An administrator cannot make a different type of session.
  if (out.type != profile.type) {
    return profile;
  }
  // A file does not have these values.
  out.display_lu = profile.display_lu;
  out.sign_on.password = profile.sign_on.password;
  out.sign_on.ticket = profile.sign_on.ticket;
  return out;
}

}  // namespace openpcomm
