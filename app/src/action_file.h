// SPDX-License-Identifier: AGPL-3.0-only
// The files with actions: the keypad, the mouse and the toolbar.
#pragma once

#include <afxwin.h>

#include <optional>
#include <string>

#include "keyboard_dialogs.h"
#include "language.h"
#include "text.h"

namespace openpcomm {

/// Return the error text for a file that the program cannot use.
/// @param path  The path of the file.
/// @param read  False if the program cannot read the file. True if a
///              different program made it.
CString action_file_error(const CString& path, bool read);

/// Ask the user for a file.
/// @param open       True to open a file, false to save one.
/// @param extension  The extension of the files.
/// @param folder     The folder that shows first.
/// @param path       The file that shows first. It can be empty.
/// @param parent     The owner window.
/// @return The path, or an empty text if the user stops.
CString ask_action_file(bool open, const CString& extension, const CString& folder, const CString& path, CWnd* parent);

/// Read a file with actions.
/// @tparam File    The class of the content.
/// @param name     The name in the settings. It can be empty.
/// @param usual    The content if there is no file.
/// @param profile  The settings of the session.
/// @param folder   The folder for a file without a path.
/// @param error    Gets a text for the user if there is an error.
template <typename File>
File load_action_file(const std::string& name, File usual, const Profile& profile, const CString& folder,
                      CString& error) {
  if (name.empty()) {
    return usual;
  }
  const CString path = with_folder(to_window(name), folder);
  const auto text = read_file(path);
  if (const auto file = text ? File::read(IniFile(*text), keyboard_of(profile.type)) : std::nullopt) {
    return *file;
  }
  error = action_file_error(path, text.has_value()) + _T(" ") + tr("The session uses the standard functions.");
  return usual;
}

}  // namespace openpcomm
