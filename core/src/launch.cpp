// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/launch.h"

#include <algorithm>
#include <optional>

#include "openpcomm/ascii.h"

namespace openpcomm {

namespace {

/// A word of a command line.
struct Word {
  std::string text;
  bool quoted = false;
};

/// Divide a command line into words, and keep the information about quotes.
std::vector<Word> words_of(std::string_view line) {
  std::vector<Word> out;
  bool in_word = false, in_quotes = false;
  for (const char c : line) {
    if (c == '"') {
      if (!in_word) {
        out.emplace_back();
      }
      in_quotes = !in_quotes;
      in_word = true;
      out.back().quoted = true;
    } else if ((c == ' ' || c == '\t' || c == '\r' || c == '\n') && !in_quotes) {
      in_word = false;
    } else {
      if (!in_word) {
        out.emplace_back();
        in_word = true;
      }
      out.back().text += c;
    }
  }
  return out;
}

/// Return true if a text has an ending. The case has no effect.
bool ends_with(const std::string& text, std::string_view ending) {
  return text.size() >= ending.size() && ascii::same(text.substr(text.size() - ending.size()), ending);
}

/// Put the parts of a path together that has spaces but no quotes. Each
/// part before the one with an extension belongs to the path.
/// @param words       The words of a line.
/// @param first       The first word of the path.
/// @param extensions  The extensions that end the path.
void join_path(std::vector<Word>& words, std::size_t first, std::initializer_list<std::string_view> extensions) {
  const auto is_end = [&](const Word& word) {
    return std::ranges::any_of(extensions, [&](std::string_view extension) { return ends_with(word.text, extension); });
  };
  if (first >= words.size() || words[first].quoted || is_end(words[first])) {
    return;
  }
  const auto begin = words.begin() + static_cast<std::ptrdiff_t>(first);
  const auto end = std::find_if(begin, words.end(), is_end);
  if (end == words.end() || std::any_of(begin, end, [](const Word& word) { return word.quoted; })) {
    return;
  }
  for (auto word = begin + 1; word <= end; ++word) {
    begin->text += " " + word->text;
  }
  words.erase(begin + 1, end + 1);
}

/// An option of a command line.
struct Option {
  std::string name;  ///< In lower case.
  std::string value;
};

/// Read an option, for example /S=A. A path of Linux also starts with a
/// slash, thus only the names of the options are correct.
/// @return No value if the word is not an option.
std::optional<Option> read_option(const std::string& word) {
  if (word.size() < 2 || (word[0] != '/' && word[0] != '-')) {
    return std::nullopt;
  }
  const std::size_t equal = word.find('=');
  Option out{ascii::lower(word.substr(1, equal == std::string::npos ? equal : equal - 1)),
             equal == std::string::npos ? std::string() : word.substr(equal + 1)};
  static constexpr std::string_view kNames[] = {"s", "v", "m", "p", "i", "h", "q", "r", "stop"};
  return std::ranges::count(kNames, out.name) == 0 ? std::nullopt : std::optional(std::move(out));
}

/// Return the name of a program without its folder and its extension, in
/// lower case.
std::string program_name(const std::string& path) {
  const std::size_t slash = path.find_last_of("\\/:");
  std::string name = ascii::lower(slash == std::string::npos ? path : path.substr(slash + 1));
  return ends_with(name, ".exe") ? name.substr(0, name.size() - 4) : name;
}

}  // namespace

std::vector<std::string> split_command_line(std::string_view line) {
  std::vector<std::string> out;
  for (Word& word : words_of(line)) {
    out.push_back(std::move(word.text));
  }
  return out;
}

LaunchCommand LaunchCommand::parse(const std::vector<std::string>& words) {
  LaunchCommand out;
  for (const std::string& word : words) {
    const auto option = read_option(word);
    if (!option) {
      out.paths.push_back(word);
      continue;
    }
    const std::string& value = option->value;
    if (option->name == "s" && !value.empty()) {
      out.letter = value[0];
    } else if (option->name == "v") {
      out.view = value;
    } else if (option->name == "m") {
      out.macro = value;
    } else if (option->name == "p") {
      out.paths.push_back(value);
    } else if (option->name == "i") {
      out.show = LaunchShow::Icon;
    } else if (option->name == "h") {
      out.show = LaunchShow::Hidden;
    } else if (option->name == "stop") {
      out.stop_all = value.size() != 1;
      out.stop = value.size() == 1 ? value[0] : '\0';
    }
    // The option q removes a picture that this program does not have, and
    // the option r starts the batch file, which is usual here.
  }
  return out;
}

std::string LaunchCommand::text() const {
  std::string out;
  const auto add = [&out](const std::string& word) { out += (out.empty() ? "" : " ") + word; };
  for (const std::string& path : paths) {
    add("\"" + path + "\"");
  }
  if (letter != 0) {
    add(std::string("/s=") + letter);
  }
  if (!view.empty()) {
    add("\"/v=" + view + "\"");
  }
  if (!macro.empty()) {
    add("\"/m=" + macro + "\"");
  }
  if (show != LaunchShow::Window) {
    add(show == LaunchShow::Icon ? "/i" : "/h");
  }
  if (stop_all || stop != 0) {
    add(std::string("/stop=") + (stop_all ? std::string("all") : std::string(1, stop)));
  }
  return out;
}

std::string expand_variables(std::string_view path,
                             const std::function<std::optional<std::string>(const std::string&)>& find) {
  std::string out;
  while (!path.empty()) {
    const std::size_t first = path.find('%');
    const std::size_t last = first == path.npos ? path.npos : path.find('%', first + 1);
    if (last == path.npos) {
      break;
    }
    out += path.substr(0, first);
    if (const auto value = find(std::string(path.substr(first + 1, last - first - 1)))) {
      out += *value;
      path.remove_prefix(last + 1);
    } else {
      // The second % can be the start of the next name.
      out += path.substr(first, last - first);
      path.remove_prefix(last);
    }
  }
  return out.append(path);
}

BatchFile BatchFile::parse(std::string_view text) {
  BatchFile out;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find('\n'), text.size());
    const std::string line(ascii::trim(text.substr(0, end)));
    text.remove_prefix(std::min(end + 1, text.size()));
    std::vector<Word> words = words_of(line);
    join_path(words, 0, {".exe", ".com", ".bat", ".cmd"});
    // The other lines are remarks for the user, or sections.
    if (words.empty() || std::ranges::none_of(std::initializer_list<std::string_view>{".exe", ".com", ".bat", ".cmd"},
                                              [&](std::string_view item) { return ends_with(words[0].text, item); })) {
      continue;
    }
    const std::string name = program_name(words[0].text);
    if (name != "pcsws" && name != "pcomstrt" && name != "openpcomm") {
      out.items.push_back({{}, line});
      continue;
    }
    // An option can be before the path.
    std::size_t first = 1;
    while (first < words.size() && read_option(words[first].text)) {
      ++first;
    }
    join_path(words, first, {".ws", ".opg"});
    std::vector<std::string> arguments;
    for (std::size_t i = 1; i < words.size(); ++i) {
      arguments.push_back(words[i].text);
    }
    if (LaunchCommand command = LaunchCommand::parse(arguments); !command.paths.empty()) {
      out.items.push_back({std::move(command), ""});
    }
  }
  return out;
}

}  // namespace openpcomm
