// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer_command.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <vector>

namespace openpcomm {

namespace {

/// Divide text at the blanks. Quotation marks keep a name together. A
/// parenthesis at the start of a word is a word.
std::vector<std::string> split(std::string_view text) {
  std::vector<std::string> out;
  std::string word;
  bool quoted = false;
  const auto end_word = [&] {
    if (!word.empty()) {
      out.push_back(std::exchange(word, {}));
    }
  };
  for (const char c : text) {
    if (c == '"') {
      quoted = !quoted;
    } else if (c == ' ' && !quoted) {
      end_word();
    } else {
      word += c;
      if (c == '(' && word.size() == 1) {
        end_word();
      }
    }
  }
  end_word();
  return out;
}

std::string upper(std::string text) {
  std::ranges::transform(text, text.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  return text;
}

/// Reads the options. A value is in parentheses or in the next word.
class OptionReader {
 public:
  explicit OptionReader(TransferCommand& out) : out_(out) {}

  /// Return true if a word is the start of an option.
  static bool knows(const std::string& word) {
    static constexpr std::array<std::string_view, 21> kWords = {
        "ASCII", "JISCII", "CRLF", "NOCRLF", "BINARY", "APPEND", "LRECL", "RECFM", "BLKSIZE", "SPACE", "AVBLOCK",
        "TRACKS", "CYLINDERS", "TIME", "CLEAR", "NOCLEAR", "PROGRESS", "QUIET", "SRC", "REPLACE", "NEW"};
    return std::ranges::count(kWords, name_of(word)) > 0;
  }

  /// Use all words.
  void read(const std::vector<std::string>& words, std::size_t first) {
    for (at_ = first; at_ < words.size(); ++at_) {
      read_one(words);
    }
  }

 private:
  using Options = IndFileOptions;

  static std::string name_of(const std::string& word) { return upper(word.substr(0, word.find('('))); }

  /// Return the value of the option and go after it.
  std::string value(const std::vector<std::string>& words) {
    std::string text = words[at_];
    std::size_t open = text.find('(');
    if (open == std::string::npos && at_ + 1 < words.size()) {
      text = words[++at_];
      if (text == "(" && at_ + 1 < words.size()) {
        text = words[++at_];
      }
      open = text.starts_with('(') ? 0 : std::string::npos;
    }
    text = open == std::string::npos ? text : text.substr(open + 1);
    return upper(text.substr(0, text.find(')')));
  }
  static int number(std::string_view text) {
    int out = 0;
    std::from_chars(text.data(), text.data() + text.size(), out);
    return std::max(out, 0);
  }
  void read_one(const std::vector<std::string>& words) {
    const std::string name = name_of(words[at_]);
    Options& options = out_.options;
    const auto space = [&options](Options::Space unit) { options.space = unit; };
    if (name == "ASCII" || name == "JISCII") {
      options.text = true;
    } else if (name == "CRLF") {
      options.lines = true;
    } else if (name == "NOCRLF") {
      options.lines = false;
    } else if (name == "BINARY") {
      options.text = false;
    } else if (name == "APPEND") {
      options.append = true;
    } else if (name == "LRECL") {
      options.record_length = number(value(words));
    } else if (name == "BLKSIZE") {
      options.block_size = number(value(words));
    } else if (name == "RECFM") {
      const std::string format = value(words);
      options.format = format.starts_with('F')   ? Options::RecordFormat::Fixed
                       : format.starts_with('V') ? Options::RecordFormat::Variable
                       : format.starts_with('U') ? Options::RecordFormat::Undefined
                                                 : Options::RecordFormat::Default;
    } else if (name == "SPACE") {
      const std::string sizes = value(words);
      const std::size_t comma = sizes.find(',');
      options.primary = number(sizes.substr(0, comma));
      options.secondary = comma == std::string::npos ? 0 : number(sizes.substr(comma + 1));
    } else if (name == "TRACKS") {
      space(Options::Space::Tracks);
    } else if (name == "CYLINDERS") {
      space(Options::Space::Cylinders);
    } else if (name == "AVBLOCK") {
      space(Options::Space::Blocks);
      options.average_block = number(value(words));
    } else if (name == "TIME") {
      out_.timeout = number(value(words));
    } else if (name == "CLEAR" || name == "NOCLEAR") {
      out_.clear = name == "CLEAR";
    } else if (name != "PROGRESS" && name != "QUIET" && !name.empty() && name != ")") {
      // The host program knows the other options.
      options.other += (options.other.empty() ? "" : " ") + words[at_];
    }
  }

  TransferCommand& out_;
  std::size_t at_ = 0;
};

}  // namespace

std::optional<TransferCommand> TransferCommand::parse(std::string_view text) {
  const std::vector<std::string> words = split(text);
  TransferCommand out;
  out.options.text = false;
  out.options.lines = false;
  std::size_t at = 1;
  for (; at < words.size() && words[at] != "(" && !(at > 1 && OptionReader::knows(words[at])); ++at) {
    out.host += (at > 1 ? " " : "") + words[at];
  }
  if (out.host.empty()) {
    return std::nullopt;
  }
  out.local = words[0];
  OptionReader(out).read(words, at);
  return out;
}

}  // namespace openpcomm
