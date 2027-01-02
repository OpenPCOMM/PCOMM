// SPDX-License-Identifier: AGPL-3.0-only
// A text file with sections, keys and values.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace openpcomm {

/// An INI file in memory. A change keeps the order, the comments and the
/// keys that the program does not know. Names do not have a case.
class IniFile {
 public:
  IniFile() = default;
  /// Read a file from text.
  /// @param text  The bytes of the file. UTF-16 with a byte order mark
  ///              becomes UTF-8.
  explicit IniFile(const std::string& text);

  /// Return a value without the spaces around it.
  /// @return No value if the file does not have the key.
  std::optional<std::string> get(const std::string& section, const std::string& key) const;
  /// Return a value, or a different text if the file does not have the key.
  std::string get(const std::string& section, const std::string& key, const std::string& fallback) const;
  /// Set a value. The function adds the section and the key if necessary.
  void set(const std::string& section, const std::string& key, const std::string& value);

  /// Return all keys of a section with their values, in the order of the file.
  std::vector<std::pair<std::string, std::string>> entries(const std::string& section) const;
  /// Return the names of the sections, in the order of the file.
  std::vector<std::string> sections() const;
  /// Remove a key. The other lines stay.
  void remove(const std::string& section, const std::string& key);

  /// Return the bytes of the file, with the line ends of Windows.
  std::string text() const;

 private:
  /// One line. A section line has no key. Other text has no name at all.
  struct Line {
    std::string text;
    std::string section;  ///< The section that the line is in.
    std::string key;
    std::string value;
  };
  const Line* find(const std::string& section, const std::string& key) const;

  std::vector<Line> lines_;
};

}  // namespace openpcomm
