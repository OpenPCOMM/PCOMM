// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/host_pages.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr int kLimit = 255;

/// Return a value if it is in its limits, else the other one.
int valid(int value, int low, int high, int other) { return value >= low && value <= high ? value : other; }

/// Return the first tab stop after a position, or 0.
int next_stop(const std::vector<int>& stops, int position) {
  int out = 0;
  for (const int stop : stops) {
    if (stop > position && (out == 0 || stop < out)) {
      out = stop;
    }
  }
  return out;
}

/// Return true if the printer shows nothing at a position.
bool is_plain_space(char32_t character, const PrintStyle& style) {
  return character == U' ' && !style.underline && !style.reverse;
}

}  // namespace

std::vector<PrintPage> fit_pages(const std::vector<PrintPage>& pages, const PageSetup& setup, PaperSize paper) {
  constexpr int kUsualWidth = 8 * kInch;  // 80 characters with 10 in one inch.
  const PrintPage empty = PrintGrid::make(setup, paper, 0, 0).page();
  // All pages have the same scale. Short jobs look the same as long ones.
  int width = kUsualWidth, height = 1;
  for (const PrintPage& page : pages) {
    height = std::max(height, page.paper.height);
    for (const PrintRun& run : page.runs) {
      width = std::max(width, run.x + run.pitch * static_cast<int>(run.text.size()));
      height = std::max(height, run.y + run.height);
    }
  }
  const int wide = std::min(paper.width - 2 * empty.left, width), high = std::min(paper.height - 2 * empty.top, height);
  const auto across = [&](int value) { return static_cast<int>(static_cast<std::int64_t>(value) * wide / width); };
  const auto down = [&](int value) { return static_cast<int>(static_cast<std::int64_t>(value) * high / height); };
  std::vector<PrintPage> out;
  for (const PrintPage& page : pages) {
    out.push_back(empty);
    out.back().drawer = page.drawer;
    for (PrintRun run : page.runs) {
      run.x = empty.left + across(run.x);
      run.y = empty.top + down(run.y);
      run.pitch = std::max(across(run.pitch), 1);
      run.height = std::max(down(run.height), 1);
      if (!setup.color) {
        run.style.color = 0;
      }
      out.back().runs.push_back(std::move(run));
    }
  }
  return out;
}

void HostPages::reset() {
  static_cast<void>(take());
  reset_form();
  start_page(top_);
}

void HostPages::reset_form() {
  style = {};
  set_horizontal(0, 0, {});
  set_vertical(0, 0, 0, {});
  set_pitch(0);
  set_line_height(0);
  set_paper({0, 0});
  drawer_ = indent_ = 0;
  spacing_ = 1;
}

HostJob HostPages::take() {
  finish_line();
  if (!page_.runs.empty()) {
    finish_page();
  }
  HostJob out;
  if (has_text_) {
    out.pages = std::move(pages_);
  } else {
    out.raw = std::move(raw_);
  }
  pages_.clear();
  raw_.clear();
  output_ = has_text_ = started_ = false;
  column_ = left_;
  x_ = 0;
  start_page(top_);
  return out;
}

// ---------------------------------------------------------------------------
// The form

void HostPages::set_horizontal(int columns, int left, std::vector<int> tabs) {
  const bool at_start = column_ == left_ && layers_.empty();
  columns_ = valid(columns, 1, kLimit, options_.columns);
  left_ = valid(left, 1, columns_, 1);
  tabs_ = std::move(tabs);
  column_ = at_start ? left_ : std::max(column_, left_);
}

void HostPages::set_vertical(int lines, int top, int bottom, std::vector<int> tabs) {
  const bool at_top = line_ == top_;
  lines_ = valid(lines, 1, kLimit, options_.lines);
  top_ = valid(top, 1, lines_, 1);
  bottom_ = valid(bottom, top_, lines_, lines_);
  vertical_tabs_ = std::move(tabs);
  // The paper is at the top of the form, thus it is at the new top margin.
  if (at_top && line_ != top_ && layers_.empty() && page_.runs.empty()) {
    start_page(top_);
  }
}

void HostPages::set_pitch(int pitch) {
  const int wanted = pitch > 0 ? pitch : kInch / std::max(options_.characters_per_inch, 1);
  if (wanted != pitch_) {
    finish_line();
    // The next character starts where the last one ended.
    x_ += (column_ - 1) * (pitch_ - wanted);
    pitch_ = wanted;
  }
}

void HostPages::set_line_height(int height) {
  const int wanted = height > 0 ? height : kInch / std::max(options_.lines_per_inch, 1);
  if (wanted != height_) {
    finish_line();
    if (page_.runs.empty()) {
      y_ = (line_ - 1) * wanted;
    }
    height_ = wanted;
  }
}

// ---------------------------------------------------------------------------
// The print position

/// Put column 1 at the left side of the paper again after a change of the pitch.
void HostPages::restart_line() {
  if (x_ != 0) {
    finish_line();
    x_ = 0;
  }
}

/// Move the paper up.
/// @param lines  The number of lines.
void HostPages::move_down(int lines) {
  finish_line();
  shift_ = 0;
  started_ = true;
  line_ += lines;
  y_ += lines * height_;
}

/// Go to the next page if the print position is below the bottom margin. This
/// waits for the next character: a form feed there uses no second page.
void HostPages::settle() {
  if (line_ > bottom_) {
    finish_page();
    start_page(top_);
  }
}

/// Put the print position on a new page. The column does not change.
/// @param line  The line.
void HostPages::start_page(int line) {
  layers_.clear();
  page_ = {};
  shift_ = 0;
  line_ = line;
  y_ = (line - 1) * height_;
}

void HostPages::new_line() {
  carriage_return();
  move_down(spacing_);
  for (int i = 0; i < indent_ && column_ < columns_; ++i) {
    // A space here could start a new line again.
    const int stop = next_stop(tabs_, column_);
    column_ = stop > 0 && stop <= columns_ ? stop : column_ + 1;
  }
}

void HostPages::tab() {
  if (const int stop = next_stop(tabs_, column_); stop > 0 && stop <= columns_) {
    column_ = stop;
  } else {
    put(U' ');
  }
}

void HostPages::indent() {
  ++indent_;
  tab();
}

void HostPages::vertical_tab() {
  const int stop = next_stop(vertical_tabs_, line_);
  move_down(stop > 0 && stop <= bottom_ ? stop - line_ : 1);
}

void HostPages::skip_to_channel(int channel) {
  const std::size_t index = static_cast<std::size_t>(std::max(channel - 2, 0));
  const int stop = channel == 1 ? top_ : index < vertical_tabs_.size() ? vertical_tabs_[index] : 0;
  if (stop == 0 || stop > lines_) {
    line_feed();
  } else if (stop > line_) {
    move_down(stop - line_);
  } else if (started_ || output_ || !options_.ignore_first_form_feed) {
    started_ = true;
    finish_page();
    start_page(stop);
  }
}

void HostPages::form_feed() {
  carriage_return();
  if (!started_ && !output_ && options_.ignore_first_form_feed) {
    return;
  }
  started_ = true;
  finish_page();
  start_page(top_);
}

void HostPages::to_column(int column) {
  settle();
  column_ = std::clamp(column, 1, columns_);
}

void HostPages::to_line(int line) {
  settle();
  const int wanted = std::clamp(line, 1, lines_);
  if (wanted < line_) {
    finish_page();
    start_page(wanted);
  } else {
    move_down(wanted - line_);
  }
}

void HostPages::shift(int distance) {
  finish_line();
  shift_ += distance;
}

// ---------------------------------------------------------------------------
// The characters

/// Print a character at a column of the current line.
void HostPages::set_cell(std::size_t column, const Cell& cell) {
  for (Layer& layer : layers_) {
    layer.resize(std::max(layer.size(), column + 1));
    Cell& old = layer[column];
    if (old.character == 0 || is_plain_space(old.character, old.style)) {
      old = cell;
      return;
    }
    if (old.character == cell.character) {
      // A printer makes bold text with two prints of each character.
      old.style.bold = true;
      old.style.underline = old.style.underline || cell.style.underline;
      return;
    }
    if (cell.character == U'_' || old.character == U'_') {
      old.character = old.character == U'_' ? cell.character : old.character;
      old.style.underline = true;
      return;
    }
  }
  layers_.emplace_back(column + 1).back() = cell;
}

void HostPages::put(char32_t character) {
  if (line_full()) {
    new_line();
  }
  settle();
  const bool visible = !is_plain_space(character, style);
  const auto column = static_cast<std::size_t>(column_ - 1);
  // A space does not remove a character from the paper.
  if (visible || layers_.empty() || layers_.front().size() <= column || layers_.front()[column].character == 0) {
    set_cell(column, {character, style});
  }
  output_ = true;
  has_text_ = has_text_ || visible;
  ++column_;
}

void HostPages::put_data(ByteView data) {
  settle();
  finish_line();
  page_with_form().runs.push_back({x_ + (column_ - 1) * pitch_, y_ + shift_, pitch_, height_, {}, {}, Bytes(data.begin(), data.end())});
  append(raw_, data);
  output_ = true;
  column_ += static_cast<int>(data.size());
  // Codes for the printer are usually longer than a line, but they print less.
  column_ = std::min(column_, columns_ + 1);
}

void HostPages::underline_word() {
  if (layers_.empty()) {
    return;
  }
  Layer& layer = layers_.front();
  for (int column = std::min(column_ - 1, static_cast<int>(layer.size())); column > 0; --column) {
    Cell& cell = layer[static_cast<std::size_t>(column - 1)];
    if (cell.character == 0 || cell.character == U' ' || cell.character == U'_' || cell.style.underline) {
      break;
    }
    cell.style.underline = true;
  }
}

/// Add the characters of the line to the page. Characters with the same style
/// that are side by side become one run.
void HostPages::finish_line() {
  for (const Layer& layer : layers_) {
    std::size_t column = 0;
    while (column < layer.size()) {
      const Cell& first = layer[column];
      if (first.character == 0 || is_plain_space(first.character, first.style)) {
        ++column;
        continue;
      }
      std::u32string text;
      std::size_t length = 0;  // The length without the spaces at the end.
      for (std::size_t at = column; at < layer.size(); ++at) {
        const Cell& cell = layer[at];
        if (cell.character == 0 || !(cell.style == first.style)) {
          break;
        }
        text.push_back(cell.character);
        if (!is_plain_space(cell.character, cell.style)) {
          length = text.size();
        }
      }
      text.resize(length);
      page_with_form().runs.push_back({x_ + static_cast<int>(column) * pitch_, y_ + shift_, pitch_, height_, first.style, text});
      column += length;
    }
  }
  layers_.clear();
}

/// Return the page. Before its first text, it gets the size of the form.
PrintPage& HostPages::page_with_form() {
  if (page_.runs.empty()) {
    page_.paper = {paper_.width > 0 ? paper_.width : columns_ * pitch_,
                   paper_.height > 0 ? paper_.height : lines_ * height_};
    page_.drawer = drawer_;
  }
  return page_;
}

void HostPages::finish_page() {
  finish_line();
  pages_.push_back(page_with_form());
  page_ = {};
}

}  // namespace openpcomm
