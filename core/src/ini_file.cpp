// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ini_file.h"

#include <algorithm>

#include "openpcomm/ascii.h"
#include "file_text.h"

namespace openpcomm {

IniFile::IniFile(const std::string& bytes) {
  const std::string text = decode_marked_text(bytes);
  std::string section;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    Line line;
    line.text = text.substr(start, end - start);
    if (line.text.ends_with('\r')) {
      line.text.pop_back();
    }
    start = end + 1;
    const std::string_view content = ascii::trim(line.text);
    if (content.starts_with('[') && content.ends_with(']')) {
      section = ascii::trim(content.substr(1, content.size() - 2));
    } else if (const std::size_t equals = content.find('=');
               equals != std::string::npos && !content.starts_with(';')) {
      line.key = ascii::trim(content.substr(0, equals));
      line.value = ascii::trim(content.substr(equals + 1));
    }
    line.section = section;
    lines_.push_back(std::move(line));
  }
}

const IniFile::Line* IniFile::find(const std::string& section, const std::string& key) const {
  const auto found = std::ranges::find_if(lines_, [&](const Line& line) {
    return !line.key.empty() && ascii::same(line.section, section) && ascii::same(line.key, key);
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
    return ascii::same(item.section, section) && !ascii::trim(item.text).empty();
  });
  if (last != lines_.rend()) {
    lines_.insert(last.base(), std::move(line));
    return;
  }
  lines_.push_back({"[" + section + "]", section, {}, {}});
  lines_.push_back(std::move(line));
}

std::vector<std::pair<std::string, std::string>> IniFile::entries(const std::string& section) const {
  std::vector<std::pair<std::string, std::string>> out;
  for (const Line& line : lines_) {
    if (!line.key.empty() && ascii::same(line.section, section)) {
      out.emplace_back(line.key, line.value);
    }
  }
  return out;
}

std::vector<std::string> IniFile::sections() const {
  std::vector<std::string> out;
  for (const Line& line : lines_) {
    const auto is_name = [&](const std::string& name) { return ascii::same(name, line.section); };
    if (!line.section.empty() && std::ranges::none_of(out, is_name)) {
      out.push_back(line.section);
    }
  }
  return out;
}

void IniFile::remove(const std::string& section, const std::string& key) {
  std::erase_if(lines_, [&](const Line& line) {
    return !line.key.empty() && ascii::same(line.section, section) && ascii::same(line.key, key);
  });
}

std::string IniFile::text() const {
  std::string out;
  for (const Line& line : lines_) {
    out += line.text + "\r\n";
  }
  return out;
}

}  // namespace openpcomm
