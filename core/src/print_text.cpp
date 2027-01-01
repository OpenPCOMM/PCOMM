// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/print_text.h"

#include <algorithm>
#include <utility>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr char32_t kEscape = 0x1b, kCsi = 0x9b, kCancel = 0x18;

/// Remove the rest of an escape sequence from the start of a text.
/// @param text   The text after the first character of the sequence.
/// @param first  The first character: ESC or CSI.
void skip_sequence(std::string_view& text, char32_t first) {
  const auto skip_until = [&text](auto is_end) {
    while (!text.empty() && !is_end(take_utf8(text))) {
    }
  };
  const auto is_final = [](char32_t c) { return c >= 0x40 && c <= 0x7e; };
  if (first == kCsi) {
    skip_until(is_final);
    return;
  }
  const char32_t kind = text.empty() ? 0 : take_utf8(text);
  if (kind == '[') {
    skip_until(is_final);
  } else if (kind == 'P' || kind == ']' || kind == '^' || kind == '_' || kind == 'X') {
    // A string ends with ESC \, ST or BEL.
    skip_until([](char32_t c) { return c == kEscape || c == 0x9c || c == 0x07 || c == kCancel; });
    if (text.starts_with('\\')) {
      text.remove_prefix(1);
    }
  } else if (kind >= 0x20 && kind < 0x30) {
    skip_until([](char32_t c) { return c >= 0x30; });
  }
}

}  // namespace

void PrintJob::add(std::string_view text, Clock::time_point now) {
  if (!text.empty()) {
    text_ += text;
    last_ = now;
  }
}

std::optional<std::string> PrintJob::take(Clock::time_point now) {
  const bool complete = !text_.empty() && (now - last_ >= kQuietTime || text_.size() >= kMaxSize);
  return complete ? std::optional(take_all()) : std::nullopt;
}

std::string PrintJob::take_all() { return std::exchange(text_, {}); }

PrintText::PrintText(std::string_view text) : pages_(1, Page(1)) {
  constexpr std::size_t kTab = 8;
  std::size_t column = 0;
  while (!text.empty()) {
    const char32_t c = take_utf8(text);
    std::u32string& line = pages_.back().back();
    switch (c) {
      case '\b': column -= column > 0 ? 1 : 0; break;
      case '\t': column = (column / kTab + 1) * kTab; break;
      case '\r': column = 0; break;
      case '\n':
      case '\v':
        pages_.back().emplace_back();
        column = 0;
        break;
      case '\f':
        pages_.emplace_back(1);
        column = 0;
        break;
      case kEscape:
      case kCsi: skip_sequence(text, c); break;
      default:
        if (c < 0x20 || (c >= 0x7f && c < 0xa0)) {
          break;
        }
        line.resize(std::max(line.size(), column + 1), U' ');
        // A space on top of a character does not remove it from the paper.
        if (c != U' ') {
          line[column] = c;
        }
        ++column;
    }
  }
  // The text after the last line end or form feed is not a line or a page.
  for (Page& page : pages_) {
    if (page.back().empty()) {
      page.pop_back();
    }
  }
  if (pages_.back().empty()) {
    pages_.pop_back();
  }
  // A form feed at the start finds the paper at the top of a page.
  if (!pages_.empty() && pages_.front().empty()) {
    pages_.erase(pages_.begin());
  }
}

int PrintText::width() const {
  std::size_t out = 0;
  for (const Page& page : pages_) {
    for (const std::u32string& line : page) {
      out = std::max(out, line.size());
    }
  }
  return static_cast<int>(out);
}

std::vector<PrintText::Page> PrintText::pages(int columns, int rows) const {
  const std::size_t width = static_cast<std::size_t>(std::max(columns, 1));
  const std::size_t height = static_cast<std::size_t>(std::max(rows, 1));
  std::vector<Page> out;
  for (const Page& page : pages_) {
    out.emplace_back();
    const auto add = [&](std::u32string line) {
      if (out.back().size() == height) {
        out.emplace_back();
      }
      out.back().push_back(std::move(line));
    };
    for (const std::u32string& line : page) {
      add(line.substr(0, width));
      for (std::size_t at = width; at < line.size(); at += width) {
        add(line.substr(at, width));
      }
    }
  }
  return out;
}

}  // namespace openpcomm
