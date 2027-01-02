// SPDX-License-Identifier: AGPL-3.0-only
// The command line of the program, and the batch files that start sessions.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openpcomm {

/// How the window of a new session shows.
enum class LaunchShow : std::uint8_t { Window, Icon, Hidden };

/// The sessions that a command line starts. The options are the ones that
/// the public manuals of IBM Personal Communications give for its batch
/// files, thus the old files and shortcuts stay correct.
struct LaunchCommand {
  std::vector<std::string> paths;  ///< Profiles, groups and batch files.
  char letter = 0;                 ///< The letter of the first session, or 0 for the next free one.
  std::string view;                ///< The view to show after the start, or an empty text.
  std::string macro;               ///< The macro that starts at the connection, or an empty text.
  LaunchShow show = LaunchShow::Window;
  bool stop_all = false;           ///< Stop all sessions.
  char stop = 0;                   ///< Stop the session with this letter, or 0.

  bool operator==(const LaunchCommand&) const = default;

  /// Read a command line.
  /// @param words  The words after the name of the program.
  static LaunchCommand parse(const std::vector<std::string>& words);
  /// Return a command line with the same result.
  std::string text() const;
};

/// Divide a command line into words. Quotes keep the spaces of a path.
std::vector<std::string> split_command_line(std::string_view line);

/// Replace each %NAME% in the path of a file. A profile of IBM Personal
/// Communications can have these names in the paths of its other files.
/// @param path  The path. A name without a value stays as it is.
/// @param find  Returns the value of a name, or no value.
std::string expand_variables(std::string_view path,
                             const std::function<std::optional<std::string>(const std::string&)>& find);

/// A file that starts sessions and other programs, one in each line.
struct BatchFile {
  /// One line.
  struct Item {
    LaunchCommand sessions;  ///< It has no paths if the line is for a different program.
    std::string command;     ///< The line for a different program, or an empty text.
    bool operator==(const Item&) const = default;
  };
  std::vector<Item> items;

  /// Read a batch file. A line without a program has no effect.
  /// @param text  The content of the file.
  static BatchFile parse(std::string_view text);
};

}  // namespace openpcomm
