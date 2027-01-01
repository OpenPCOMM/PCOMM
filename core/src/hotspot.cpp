// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/hotspot.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "openpcomm/ascii.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return the characters of some rows. The index of a character is its
/// column. A row with large characters is empty.
/// @param first  The first row.
/// @param count  The number of rows.
std::vector<std::u32string> rows_of(const Screen& screen, int first, int count) {
  std::vector<DisplayCell> cells(static_cast<std::size_t>(screen.size()));
  screen.render(cells);
  std::vector<std::u32string> out(static_cast<std::size_t>(count));
  for (int row = 0; row < count; ++row) {
    const auto line = std::span(cells).subspan(static_cast<std::size_t>(first + row) * screen.columns(), screen.columns());
    if (line.front().line == LineSize::Normal) {
      std::ranges::transform(line, std::back_inserter(out[row]), &DisplayCell::character);
    }
  }
  return out;
}

/// Return text as UTF-8.
std::string to_text(std::u32string_view characters) {
  std::string out;
  for (const char32_t character : characters) {
    append_utf8(out, character);
  }
  return out;
}

constexpr bool is_digit(char c) { return c >= '0' && c <= '9'; }

}  // namespace

/// Read a function key at the start of a word: PFnn, FPnn, Fnn, or nn=text.
std::optional<Key> HotspotFinder::read_key(const std::string& word) const {
  std::size_t at = 0;
  for (const char* prefix : {"pf", "fp", "f"}) {
    if (const std::string_view text = prefix; ascii::same(std::string_view(word).substr(0, text.size()), text)) {
      at = text.size();
      break;
    }
  }
  const std::size_t start = at;
  int number = 0;
  for (; at < word.size() && is_digit(word[at]) && at < start + 3; ++at) {
    number = number * 10 + word[at] - '0';
  }
  const char next = at < word.size() ? word[at] : ' ';
  // A number alone is too frequent, thus it needs the equals sign.
  const bool ends = start == 0 ? next == '=' : ascii::lower(next) < 'a' || ascii::lower(next) > 'z';
  if (at == start || !ends) {
    return std::nullopt;
  }
  const auto key = [number](Key first, int first_number, int last) {
    return number >= first_number && number <= last
               ? std::optional(static_cast<Key>(static_cast<int>(first) + number - first_number))
               : std::nullopt;
  };
  if (type_ != KeyboardType::KeyboardVt) {
    return key(Key::Pf1, 1, 24);
  }
  return number <= 4 ? key(Key::KeypadPf1, 1, 4) : key(Key::F6, 6, 20);
}

/// Return the function of a word, without its place.
std::optional<Hotspot> HotspotFinder::read_word(const std::string& word) const {
  Hotspot out;
  if (settings_.url) {
    const std::string lower = ascii::lower(word);
    const std::size_t scheme = lower.starts_with("https://") ? 8 : lower.starts_with("http://") ? 7 : 0;
    if (lower.size() > scheme && (scheme != 0 || (lower.starts_with("www.") && lower.size() > 4))) {
      out.url = scheme != 0 ? word : "http://" + word;
      return out;
    }
  }
  if (settings_.keys) {
    if (const auto key = read_key(word)) {
      out.action = *key;
      return out;
    }
  }
  if (settings_.macros) {
    const auto macro = std::ranges::find_if(macros_, [&word](const std::string& name) { return ascii::same(name, word); });
    if (macro != macros_.end()) {
      out.action = RunMacro{*macro};
      return out;
    }
  }
  return std::nullopt;
}

/// Add the hotspots of one row.
void HotspotFinder::find_in_row(const std::u32string& text, int row, std::vector<Hotspot>& out) const {
  constexpr std::u32string_view kSpaces(U" \0", 2);
  constexpr std::string_view kOpen = "([{<\"'", kClose = ")]}>\"'.,;:!?";
  for (std::size_t start = text.find_first_not_of(kSpaces); start != std::u32string::npos;) {
    const std::size_t end = std::min(text.find_first_of(kSpaces, start), text.size());
    std::size_t first = start, last = end;
    const auto is_in = [&text](std::string_view set, std::size_t at) {
      return text[at] < 0x80 && set.find(static_cast<char>(text[at])) != std::string_view::npos;
    };
    while (first < last && is_in(kOpen, first)) {
      ++first;
    }
    while (last > first && is_in(kClose, last - 1)) {
      --last;
    }
    if (auto spot = read_word(to_text(std::u32string_view(text).substr(first, last - first)))) {
      spot->place = {row, static_cast<int>(first), static_cast<int>(last - first)};
      out.push_back(std::move(*spot));
    }
    start = text.find_first_not_of(kSpaces, end);
  }
}

std::vector<Hotspot> HotspotFinder::find_all(const Screen& screen) const {
  std::vector<Hotspot> out;
  const auto rows = rows_of(screen, 0, screen.rows());
  for (std::size_t row = 0; row < rows.size(); ++row) {
    find_in_row(rows[row], static_cast<int>(row), out);
  }
  return out;
}

std::optional<Hotspot> HotspotFinder::find_at(const Screen& screen, int row, int column) const {
  if (row < 0 || row >= screen.rows() || column < 0 || column >= screen.columns()) {
    return std::nullopt;
  }
  const std::u32string text = rows_of(screen, row, 1).front();
  std::vector<Hotspot> found;
  find_in_row(text, row, found);
  for (const Hotspot& spot : found) {
    if (column >= spot.place.column && column < spot.place.column + spot.place.length) {
      return spot;
    }
  }
  if (settings_.words && static_cast<std::size_t>(column) < text.size() && text[column] > U' ') {
    std::size_t first = column, last = column;
    while (first > 0 && text[first - 1] > U' ') {
      --first;
    }
    while (last < text.size() && text[last] > U' ') {
      ++last;
    }
    Hotspot out;
    out.place = {row, static_cast<int>(first), static_cast<int>(last - first)};
    out.action = TypeText{to_text(text.substr(first, last - first))};
    return out;
  }
  if (settings_.enter) {
    Hotspot out;
    out.place = {row, column, 1};
    out.action = Key::Enter;
    out.moves_cursor = true;
    return out;
  }
  return std::nullopt;
}

}  // namespace openpcomm
