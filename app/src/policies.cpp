// SPDX-License-Identifier: AGPL-3.0-only
#include "policies.h"

#include <algorithm>
#include <iterator>

#include "../res/resource.h"
#include "text.h"

namespace openpcomm {

namespace {

#ifdef _WIN32

/// A key of the registry that the program only reads.
class PolicyKey {
 public:
  /// @param parent  The key above this key.
  /// @param name    The path below the parent.
  PolicyKey(HKEY parent, const CString& name) {
    if (RegOpenKeyEx(parent, name, 0, KEY_READ, &key_) != ERROR_SUCCESS) {
      key_ = nullptr;
    }
  }
  PolicyKey(const PolicyKey&) = delete;
  PolicyKey& operator=(const PolicyKey&) = delete;
  ~PolicyKey() {
    if (key_ != nullptr) {
      RegCloseKey(key_);
    }
  }

  HKEY get() const { return key_; }

  /// Copy all values of the key to a section of a file.
  void copy_to(IniFile& file, const std::string& section) const {
    TCHAR name[256];
    BYTE data[2048];
    for (DWORD i = 0; key_ != nullptr; ++i) {
      DWORD name_size = static_cast<DWORD>(std::size(name));
      DWORD size = sizeof data - sizeof(TCHAR);  // The text can have no zero at its end.
      DWORD type = 0;
      const LSTATUS result = RegEnumValue(key_, i, name, &name_size, nullptr, &type, data, &size);
      if (result == ERROR_MORE_DATA) {
        continue;
      }
      if (result != ERROR_SUCCESS) {
        return;
      }
      CString value;
      if (type == REG_DWORD) {
        value.Format(_T("%lu"), *reinterpret_cast<const DWORD*>(data));
      } else if (type == REG_SZ) {
        *reinterpret_cast<TCHAR*>(data + size) = 0;
        value = reinterpret_cast<const TCHAR*>(data);
      } else {
        continue;
      }
      file.set(section, window_to_utf8(name), window_to_utf8(value));
    }
  }

  /// Return the names of the keys below this key.
  std::vector<CString> children() const {
    std::vector<CString> out;
    TCHAR name[256];
    while (key_ != nullptr && RegEnumKey(key_, static_cast<DWORD>(out.size()), name, static_cast<DWORD>(std::size(name))) ==
                                  ERROR_SUCCESS) {
      out.emplace_back(name);
    }
    return out;
  }

 private:
  HKEY key_ = nullptr;
};

/// Return the policies of the registry in the form of a file.
IniFile policy_file() {
  IniFile out;
  // The second list replaces the values of the first one.
  for (const HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
    const PolicyKey top(root, _T("Software\\Policies\\OpenPCOMM"));
    if (top.get() == nullptr) {
      continue;
    }
    for (const TCHAR* name : {_T("Locked"), _T("Program")}) {
      PolicyKey(top.get(), name).copy_to(out, window_to_utf8(name));
    }
    const PolicyKey profile(top.get(), _T("Profile"));
    for (const CString& section : profile.children()) {
      PolicyKey(profile.get(), section).copy_to(out, "Profile." + window_to_utf8(section));
    }
  }
  return out;
}

#else

/// Return the policies of the file of the administrator.
IniFile policy_file() {
#ifdef __APPLE__
  constexpr const TCHAR* kPath = _T("/Library/Application Support/OpenPCOMM/policies.ini");
#else
  constexpr const TCHAR* kPath = _T("/etc/openpcomm/policies.ini");
#endif
  return IniFile(read_file(kPath).value_or(""));
}

#endif

/// A group of commands with the same lock.
struct LockedCommands {
  UINT first;
  UINT last;
  Lock lock;
};

constexpr LockedCommands kCommands[] = {
    {ID_SESSION_NEW, ID_SESSION_SAVE_AS, Lock::Profiles},
    {ID_SAVE_ON_EXIT, ID_SAVE_ON_EXIT, Lock::Profiles},
    {IDC_NEW, IDC_NEW, Lock::Profiles},
    {IDC_CHANGE_FOLDER, IDC_CHANGE_FOLDER, Lock::Profiles},
    {IDC_SAVE_GROUP, IDC_SAVE_GROUP, Lock::Profiles},
    {ID_LINK_CONFIGURE, ID_LINK_CONFIGURE, Lock::Connection},
    {ID_LINK_AUTO_CONNECT, ID_LINK_SECURITY, Lock::Connection},
    {ID_VIEW_FONT, ID_VIEW_CURSOR, Lock::Appearance},
    {ID_VIEW_LANGUAGE, ID_VIEW_LANGUAGE, Lock::Appearance},
    {ID_VIEW_TOOLBAR, ID_VIEW_TOOLBAR, Lock::Appearance},
    {ID_VIEW_STATUS_BAR, ID_VIEW_STATUS_BAR, Lock::Appearance},
    {ID_VIEW_MENU_BAR, ID_VIEW_MENU_BAR, Lock::Appearance},
    {ID_VIEW_WINDOW_SETUP, ID_VIEW_WINDOW_SETUP, Lock::Appearance},
    {ID_VIEWS_SETUP, ID_VIEWS_SETUP, Lock::Appearance},
    {ID_RECENT_FIRST, ID_RECENT_LAST, Lock::Profiles},
    {ID_LINK_QUICK, ID_LINK_QUICK, Lock::Connection},
    {ID_KEYBOARD_SETUP, ID_KEYBOARD_SETUP, Lock::Keyboard},
    {ID_KEYPAD_SETUP, ID_KEYPAD_SETUP, Lock::Keyboard},
    {ID_HOTSPOTS_SETUP, ID_MOUSE_SETUP, Lock::Mouse},
    {ID_TOOLBAR_SETUP, ID_TOOLBAR_SAVE, Lock::Toolbar},
    {ID_BLOCK_CUT, ID_BLOCK_COPY_APPEND, Lock::Copy},
    {ID_BLOCK_COPY_LINK, ID_BLOCK_COPY_LINK, Lock::Copy},
    {ID_BLOCK_PASTE, ID_BLOCK_PASTE_NEXT, Lock::Paste},
    {ID_EDIT_OPTIONS, ID_EDIT_OPTIONS, Lock::EditSettings},
    {ID_TRANSFER_SEND, ID_TRANSFER_RECEIVE, Lock::Transfer},
    {ID_TRANSFER_FTP, ID_TRANSFER_FTP, Lock::Transfer},
    {ID_TRANSFER_TYPES, ID_TRANSFER_CICS, Lock::TransferSettings},
    {ID_MACRO_RECORD, ID_MACRO_RECORD, Lock::RecordMacros},
    {ID_MACRO_SETUP, ID_MACRO_SETUP, Lock::RecordMacros},
    {ID_MACRO_PLAY, ID_MACRO_PLAY, Lock::PlayMacros},
    {ID_SCREEN_PRINT, ID_SCREEN_PRINT, Lock::Print},
    {ID_PRINT_PICTURE, ID_PRINT_CLEAR_COLLECTION, Lock::Print},
    {ID_PRINT_SETUP, ID_PRINT_PICTURE_SETUP, Lock::PrinterSettings},
    {ID_PERMIT_PROGRAMS, ID_PERMIT_PROGRAMS, Lock::Programs},
    {ID_VIEW_TRACE, ID_VIEW_TRACE, Lock::Trace},
};

}  // namespace

const Policies& policies() {
  static const Policies out(policy_file());
  return out;
}

Lock lock_of_command(UINT id) {
  const auto group =
      std::ranges::find_if(kCommands, [id](const LockedCommands& item) { return id >= item.first && id <= item.last; });
  return group == std::end(kCommands) ? Lock::None : group->lock;
}

}  // namespace openpcomm
