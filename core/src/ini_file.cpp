// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ini_file.h"

#include <algorithm>

namespace openpcomm {

namespace {

/// Remove the spaces at the two ends of a text.
std::string trim(const std::string& text) {
  constexpr const char* kSpaces = " \t\r";
  const std::size_t first = text.find_first_not_of(kSpaces);
  return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

/// Compare two names. The case of ASCII letters has no effect.
bool same_name(const std::string& a, const std::string& b) {
  const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
  return std::ranges::equal(a, b, {}, lower, lower);
}

/// Change UTF-16 text with a byte order mark to UTF-8. Remove the byte
/// order mark of UTF-8 text.
std::string decode(const std::string& text) {
  if (text.starts_with("\xef\xbb\xbf")) {
    return text.substr(3);
  }
  const bool little = text.starts_with("\xff\xfe");
  if (!little && !text.starts_with("\xfe\xff")) {
    return text;
  }
  const auto unit = [&](std::size_t at) {
    const auto first = static_cast<unsigned char>(text[at]);
    const auto second = static_cast<unsigned char>(text[at + 1]);
    return static_cast<char32_t>(little ? second << 8 | first : first << 8 | second);
  };
  std::string out;
  for (std::size_t at = 2; at + 1 < text.size(); at += 2) {
    char32_t c = unit(at);
    if (c >= 0xd800 && c < 0xdc00 && at + 3 < text.size()) {
      at += 2;
      c = 0x10000 + ((c - 0xd800) << 10) + (unit(at) & 0x3ff);
    }
    const auto put = [&out](char32_t byte) { out.push_back(static_cast<char>(byte)); };
    if (c < 0x80) {
      put(c);
      continue;
    }
    if (c < 0x800) {
      put(0xc0 | c >> 6);
    } else {
      if (c < 0x10000) {
        put(0xe0 | c >> 12);
      } else {
        put(0xf0 | c >> 18);
        put(0x80 | (c >> 12 & 0x3f));
      }
      put(0x80 | (c >> 6 & 0x3f));
    }
    put(0x80 | (c & 0x3f));
  }
  return out;
}

}  // namespace

IniFile::IniFile(const std::string& bytes) {
  const std::string text = decode(bytes);
  std::string section;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    Line line;
    line.text = text.substr(start, end - start);
    if (line.text.ends_with('\r')) {
      line.text.pop_back();
    }
    start = end + 1;
    const std::string content = trim(line.text);
    if (content.starts_with('[') && content.ends_with(']')) {
      section = trim(content.substr(1, content.size() - 2));
    } else if (const std::size_t equals = content.find('=');
               equals != std::string::npos && !content.starts_with(';')) {
      line.key = trim(content.substr(0, equals));
      line.value = trim(content.substr(equals + 1));
    }
    line.section = section;
    lines_.push_back(std::move(line));
  }
}

const IniFile::Line* IniFile::find(const std::string& section, const std::string& key) const {
  const auto found = std::ranges::find_if(lines_, [&](const Line& line) {
    return !line.key.empty() && same_name(line.section, section) && same_name(line.key, key);
  });
  return found == lines_.end() ? nullptr : &*found;
}

std::optional<std::string> IniFile::get(const std::string& section, const std::string& key) const {
  const Line* line = find(section, key);
  return line != nullptr ? std::optional(line->value) : std::nullopt;
}

std::string IniFile::get(const std::string& section, const std::string& key, const std::string& fallback) const {
  return get(section, key).value_or(fallback);
}

void IniFile::set(const std::string& section, const std::string& key, const std::string& value) {
  Line line{key + "=" + value, section, key, value};
  if (const Line* old = find(section, key)) {
    line.text = old->key + "=" + value;
    line.key = old->key;
    lines_[static_cast<std::size_t>(old - lines_.data())] = std::move(line);
    return;
  }
  // Put the key after the last line of the section that is not empty.
  const auto last = std::find_if(lines_.rbegin(), lines_.rend(), [&](const Line& item) {
    return same_name(item.section, section) && !trim(item.text).empty();
  });
  if (last != lines_.rend()) {
    lines_.insert(last.base(), std::move(line));
    return;
  }
  lines_.push_back({"[" + section + "]", section, {}, {}});
  lines_.push_back(std::move(line));
}

std::string IniFile::text() const {
  std::string out;
  for (const Line& line : lines_) {
    out += line.text + "\r\n";
  }
  return out;
}

}  // namespace openpcomm
