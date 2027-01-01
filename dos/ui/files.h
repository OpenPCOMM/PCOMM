// SPDX-License-Identifier: AGPL-3.0-only
// Reads and writes files with the functions of the C library, which DOS and
// Linux both have.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace openpcomm::dos {

/// Read a complete file.
/// @return No value if there is an error.
std::optional<std::string> read_file(const std::string& path);
/// Write a complete file.
/// @return False if there is an error.
bool write_file(const std::string& path, const std::string& content);
/// Return the names of the files with an extension, in the order of the
/// alphabet.
/// @param folder     The directory.
/// @param extension  The extension in capital letters, for example ".WS".
std::vector<std::string> list_files(const std::string& folder, const std::string& extension);
/// Return true if a name ends with an extension. The case is not important.
bool has_extension(const std::string& name, const std::string& extension);
/// Return the name of a file without its directory and its extension.
std::string file_title(const std::string& path);

}  // namespace openpcomm::dos
