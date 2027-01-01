// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ftp_list.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <string_view>
#include <utility>

namespace openpcomm {

namespace {

/// A word of a line and its place.
struct Word {
  std::string_view text;
  std::size_t at = 0;
};

std::vector<Word> words_of(std::string_view line) {
  std::vector<Word> out;
  for (std::size_t at = line.find_first_not_of(" \t"); at != std::string_view::npos;) {
    const std::size_t end = std::min(line.find_first_of(" \t", at), line.size());
    out.push_back({line.substr(at, end - at), at});
    at = line.find_first_not_of(" \t", end);
  }
  return out;
}

/// Return a text as a number, or no value.
std::optional<std::uint64_t> number(std::string_view text) {
  std::uint64_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  return result.ec == std::errc() && result.ptr == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

/// Return true if a text has the form of a pattern. In the pattern, 9 is a
/// digit, and the other characters are the same in the text.
bool is_like(std::string_view text, std::string_view pattern) {
  return std::ranges::equal(text, pattern, [](char c, char form) { return form == '9' ? c >= '0' && c <= '9' : c == form; });
}

/// A form of a list.
class ListForm {
 public:
  virtual ~ListForm() = default;
  /// Return true if the first line tells that the list has this form. Such a
  /// line has the titles of the columns.
  virtual bool is_title(const std::vector<Word>& words) const {
    static_cast<void>(words);
    return false;
  }
  /// Read a line.
  /// @return No value if the line does not have this form.
  virtual std::optional<FtpEntry> read(std::string_view line, const std::vector<Word>& words) const = 0;

 protected:
  /// Return the titles at the start of a line.
  static bool starts_with(const std::vector<Word>& words, std::initializer_list<std::string_view> titles) {
    return words.size() >= titles.size() &&
           std::equal(titles.begin(), titles.end(), words.begin(),
                      [](std::string_view title, const Word& word) { return title == word.text; });
  }
  /// Return the texts of some words with a space between them.
  static std::string join(const std::vector<Word>& words, std::size_t first, std::size_t count) {
    std::string out;
    for (std::size_t i = first; i < first + count && i < words.size(); ++i) {
      out += (out.empty() ? "" : " ") + std::string(words[i].text);
    }
    return out;
  }
};

/// The command ls -l of UNIX. The column of the group is not always there.
class UnixForm final : public ListForm {
 public:
  std::optional<FtpEntry> read(std::string_view line, const std::vector<Word>& words) const override {
    if (words.size() < 7 || words[0].text.size() < 10 ||
        std::string_view("-dlbcps").find(line[0]) == std::string_view::npos) {
      return std::nullopt;
    }
    constexpr std::string_view kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
    for (std::size_t i = 3; i + 2 < words.size(); ++i) {
      const std::size_t month = kMonths.find(words[i].text);
      const bool date = words[i].text.size() == 3 && month != std::string_view::npos && month % 3 == 0;
      const bool iso = is_like(words[i].text, "9999-99-99");
      const auto size = number(words[i - 1].text);
      if (!size || (!date && !iso)) {
        continue;
      }
      const std::size_t name = i + (iso ? 2 : 3);
      if (name >= words.size()) {
        return std::nullopt;
      }
      FtpEntry out;
      out.name = line.substr(words[name - 1].at + words[name - 1].text.size() + 1);
      out.folder = line[0] == 'd';
      if (!out.folder) {
        out.size = size;
      }
      out.time = join(words, i, name - i);
      if (line[0] == 'l') {
        // The program does not know the type of the target.
        out.size.reset();
        out.name.resize(std::min(out.name.find(" -> "), out.name.size()));
      }
      return out;
    }
    return std::nullopt;
  }
};

/// The command DIR of Windows.
class WindowsForm final : public ListForm {
 public:
  std::optional<FtpEntry> read(std::string_view line, const std::vector<Word>& words) const override {
    if (words.size() < 4 || !(is_like(words[0].text, "99-99-99") || is_like(words[0].text, "99-99-9999"))) {
      return std::nullopt;
    }
    FtpEntry out;
    out.folder = words[2].text == "<DIR>";
    out.size = number(words[2].text);
    out.name = line.substr(words[3].at);
    out.time = join(words, 0, 2);
    return out.folder || out.size ? std::optional(out) : std::nullopt;
  }
};

/// The objects of IBM i: the owner, the size, the date, the time, the type and
/// the name. The line of a member has only the owner, the type and the name.
class IbmIForm final : public ListForm {
 public:
  std::optional<FtpEntry> read(std::string_view line, const std::vector<Word>& words) const override {
    const auto type = std::ranges::find_if(words, [](const Word& word) { return word.text.starts_with('*'); });
    const auto place = static_cast<std::size_t>(type - words.begin());
    if (type == words.end() || (place != 1 && place != 4) || place + 1 >= words.size()) {
      return std::nullopt;
    }
    FtpEntry out;
    out.name = line.substr(words[place + 1].at);
    out.folder = out.name.ends_with('/') || type->text == "*DIR" || type->text == "*LIB" || type->text == "*DDIR" ||
                 type->text == "*FLR";
    if (out.name.size() > 1 && out.name.ends_with('/')) {
      out.name.pop_back();
    }
    if (place == 4) {
      if (!out.folder) {
        out.size = number(words[1].text);
      }
      out.time = join(words, 2, 2);
    }
    return out;
  }
};

/// The data sets of z/OS.
class DataSetForm final : public ListForm {
 public:
  bool is_title(const std::vector<Word>& words) const override { return starts_with(words, {"Volume", "Unit"}); }
  std::optional<FtpEntry> read(std::string_view, const std::vector<Word>& words) const override {
    if (words.size() < 2) {
      return std::nullopt;
    }
    FtpEntry out;
    out.name = words.back().text;
    if (words.size() > 2) {
      const std::string_view organization = words[words.size() - 2].text;
      out.folder = organization == "PO" || organization == "PO-E" || organization == "Directory";
      if (is_like(words[2].text, "9999/99/99")) {
        out.time = words[2].text;
      }
    }
    return out;
  }
};

/// The members of a partitioned data set. Only the editor of the host makes
/// the values after the name.
class MemberForm final : public ListForm {
 public:
  bool is_title(const std::vector<Word>& words) const override {
    return starts_with(words, {"Name", "VV.MM"}) || starts_with(words, {"Name", "Size", "TTR"});
  }
  std::optional<FtpEntry> read(std::string_view, const std::vector<Word>& words) const override {
    FtpEntry out;
    out.name = words[0].text;
    if (words.size() > 4 && is_like(words[3].text, "9999/99/99")) {
      out.time = join(words, 3, 2);
    }
    return out;
  }
};

/// The jobs of z/OS, after the command SITE FILETYPE=JES.
class JobForm final : public ListForm {
 public:
  bool is_title(const std::vector<Word>& words) const override { return starts_with(words, {"JOBNAME", "JOBID"}); }
  std::optional<FtpEntry> read(std::string_view, const std::vector<Word>& words) const override {
    if (words.size() < 2) {
      return std::nullopt;
    }
    return FtpEntry{.name = std::string(words[1].text), .time = join(words, 0, 1)};
  }
};

/// Do a function with each line that is not empty.
void each_line(const std::string& text, const std::function<void(std::string_view)>& function) {
  for (std::string_view rest = text; !rest.empty();) {
    const std::size_t end = std::min(rest.find('\n'), rest.size());
    std::string_view line = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      function(line);
    }
  }
}

/// Return true for the names of the folder itself and of the one above it.
bool is_own(const std::string& name) { return name.empty() || name == "." || name == ".."; }

}  // namespace

std::vector<FtpEntry> read_ftp_facts(const std::string& text) {
  std::vector<FtpEntry> out;
  each_line(text, [&out](std::string_view line) {
    const std::size_t end = line.find(' ');
    if (end == std::string_view::npos) {
      return;
    }
    FtpEntry entry;
    entry.name = line.substr(end + 1);
    bool other = false;
    for (std::string_view facts = line.substr(0, end); !facts.empty();) {
      const std::size_t stop = std::min(facts.find(';'), facts.size());
      const std::string_view fact = facts.substr(0, stop);
      facts.remove_prefix(std::min(stop + 1, facts.size()));
      const std::size_t equal = std::min(fact.find('='), fact.size());
      std::string key(fact.substr(0, equal));
      std::ranges::transform(key, key.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
      const std::string_view value = fact.substr(std::min(equal + 1, fact.size()));
      if (key == "type") {
        other = value == "cdir" || value == "pdir";
        entry.folder = value == "dir";
      } else if (key == "size") {
        entry.size = number(value);
      } else if (key == "modify" && value.size() >= 12) {
        const std::string time(value);
        entry.time = time.substr(0, 4) + '-' + time.substr(4, 2) + '-' + time.substr(6, 2) + ' ' + time.substr(8, 2) +
                     ':' + time.substr(10, 2);
      }
    }
    if (entry.folder) {
      entry.size.reset();
    }
    if (!other && !is_own(entry.name)) {
      out.push_back(std::move(entry));
    }
  });
  return out;
}

std::vector<FtpEntry> read_ftp_list(const std::string& text) {
  static const UnixForm unix_form;
  static const WindowsForm windows;
  static const IbmIForm ibm_i;
  static const DataSetForm data_sets;
  static const MemberForm members;
  static const JobForm jobs;
  const ListForm* form = nullptr;  // The form from the titles.
  std::vector<FtpEntry> out;
  bool first = true;
  each_line(text, [&](std::string_view line) {
    const auto words = words_of(line);
    if (std::exchange(first, false)) {
      for (const ListForm* const item : std::initializer_list<const ListForm*>{&data_sets, &members, &jobs}) {
        if (item->is_title(words)) {
          form = item;
          return;
        }
      }
      if (words.size() == 2 && words[0].text == "total" && number(words[1].text)) {
        return;
      }
    }
    std::optional<FtpEntry> entry;
    if (form != nullptr) {
      entry = form->read(line, words);
    } else {
      for (const ListForm* const item : std::initializer_list<const ListForm*>{&unix_form, &windows, &ibm_i}) {
        if (!entry) {
          entry = item->read(line, words);
        }
      }
    }
    if (!entry) {
      entry = FtpEntry{.name = std::string(line)};
    }
    if (!is_own(entry->name)) {
      out.push_back(std::move(*entry));
    }
  });
  return out;
}

}  // namespace openpcomm
