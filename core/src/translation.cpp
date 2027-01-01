// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/translation.h"

#include <algorithm>

namespace openpcomm {
namespace {

/// Read the text between the quotation marks of a line.
/// @param line  The line, for example msgid "One\nTwo".
std::string quoted(std::string_view line) {
  const std::size_t first = line.find('"'), last = line.rfind('"');
  std::string out;
  if (first == last) {
    return out;
  }
  for (std::size_t i = first + 1; i < last; ++i) {
    if (line[i] != '\\' || i + 1 == last) {
      out += line[i];
      continue;
    }
    const char next = line[++i];
    out += next == 'n' ? '\n' : next == 't' ? '\t' : next == 'r' ? '\r' : next;
  }
  return out;
}

/// Return true if a text has a place for a value, for example %1.
/// @param at  The position of the percent sign.
bool is_place(std::string_view text, std::size_t at) {
  return text[at] == '%' && at + 1 < text.size() && text[at + 1] >= '1' && text[at + 1] <= '9';
}

}  // namespace

std::string with_values(std::string_view format, const std::vector<std::string>& values) {
  std::string out;
  for (std::size_t i = 0; i < format.size(); ++i) {
    if (is_place(format, i) && static_cast<std::size_t>(format[i + 1] - '1') < values.size()) {
      out += values[static_cast<std::size_t>(format[++i] - '1')];
    } else {
      out += format[i];
    }
  }
  return out;
}

Translation::Translation(std::string_view po) {
  std::string english, translated;
  std::string* current = nullptr;
  const auto store = [&] {
    if (current == &translated && !translated.empty()) {
      texts_.insert_or_assign(english, translated);
    }
  };
  while (!po.empty()) {
    const std::size_t end = std::min(po.find('\n'), po.size());
    const std::string_view line = po.substr(0, end);
    po.remove_prefix(std::min(end + 1, po.size()));
    if (line.starts_with("msgid ")) {
      store();
      english = quoted(line);
      current = &english;
    } else if (line.starts_with("msgstr ")) {
      translated = quoted(line);
      current = &translated;
    } else if (line.starts_with('"') && current != nullptr) {
      *current += quoted(line);
    }
  }
  store();
  for (const auto& [key, text] : texts_) {
    if (Pattern item = pattern(key, text); !item.places.empty() && item.letters > 1) {
      patterns_.push_back(std::move(item));
    }
  }
  std::ranges::sort(patterns_, [](const Pattern& a, const Pattern& b) {
    return a.letters != b.letters ? a.letters > b.letters : a.parts < b.parts;
  });
}

std::string Translation::header(std::string_view name) const {
  const auto found = texts_.find("");
  const std::string all = "\n" + (found == texts_.end() ? "" : found->second);
  const std::string start = "\n" + std::string(name) + ": ";
  const std::size_t at = all.find(start);
  return at == std::string::npos ? "" : all.substr(at + start.size(), all.find('\n', at + 1) - at - start.size());
}

std::string Translation::find(const std::string& english) const {
  const auto found = english.empty() ? texts_.end() : texts_.find(english);
  return found == texts_.end() ? english : found->second;
}

/// Divide an English text at its places.
Translation::Pattern Translation::pattern(const std::string& english, const std::string& translated) {
  Pattern out{{""}, {}, 0, &translated};
  for (std::size_t i = 0; i < english.size(); ++i) {
    if (is_place(english, i)) {
      out.places.push_back(english[++i] - '0');
      out.parts.emplace_back();
    } else {
      out.parts.back() += english[i];
      ++out.letters;
    }
  }
  return out;
}

/// Compare a message with a pattern.
/// @param values  Gets the value of each place.
bool Translation::match(const Pattern& pattern, std::string_view text, std::vector<std::string>& values) {
  const std::string &first = pattern.parts.front(), &last = pattern.parts.back();
  if (text.size() < pattern.letters + pattern.places.size() || !text.starts_with(first) || !text.ends_with(last)) {
    return false;
  }
  text.remove_prefix(first.size());
  text.remove_suffix(last.size());
  values.assign(9, "");
  for (std::size_t i = 0; i < pattern.places.size(); ++i) {
    const bool end = i + 1 == pattern.places.size();
    // A place has one character or more.
    const std::size_t next = end ? text.size() : text.find(pattern.parts[i + 1], 1);
    if (next == std::string_view::npos || next == 0) {
      return false;
    }
    values[static_cast<std::size_t>(pattern.places[i] - 1)] = text.substr(0, next);
    text.remove_prefix(end ? next : next + pattern.parts[i + 1].size());
  }
  return true;
}

/// Translate a complete text: each of its sentences, or else the text as one pattern.
/// @return False if there is no translation.
bool Translation::translate(const std::string& english, std::string& out) const {
  return translate_sentences(english, out) || translate_pattern(english, out);
}

/// Translate a text that has more than one sentence.
/// @return False if a sentence has no translation.
bool Translation::translate_sentences(const std::string& english, std::string& out) const {
  for (std::size_t at = english.find(". "); at != std::string::npos; at = english.find(". ", at + 1)) {
    std::string rest;
    if (translate_pattern(english.substr(0, at + 1), out) && translate(english.substr(at + 2), rest)) {
      out += " " + rest;
      return true;
    }
  }
  return false;
}

/// Translate a text that is one key, or that agrees with one pattern.
/// @return False if there is no such text.
bool Translation::translate_pattern(const std::string& english, std::string& out) const {
  if (const auto found = texts_.find(english); found != texts_.end()) {
    out = found->second;
    return true;
  }
  std::vector<std::string> values;
  for (const Pattern& item : patterns_) {
    if (match(item, english, values)) {
      std::ranges::transform(values, values.begin(), [this](const std::string& value) { return message(value); });
      out = with_values(*item.translated, values);
      return true;
    }
  }
  return false;
}

std::string Translation::message(const std::string& english) const {
  std::string out;
  if (english.empty() || texts_.empty()) {
    return english;
  }
  if (const auto found = texts_.find(english); found != texts_.end()) {
    return found->second;
  }
  if (translate(english, out)) {
    return out;
  }
  // Only some of the sentences have a translation.
  for (std::size_t at = english.find(". "); at != std::string::npos; at = english.find(". ", at + 1)) {
    if (translate_pattern(english.substr(0, at + 1), out)) {
      return out + " " + message(english.substr(at + 2));
    }
  }
  return english;
}

}  // namespace openpcomm
