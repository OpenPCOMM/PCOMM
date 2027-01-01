// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/host_pages.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr int kLimit = 255;           // For a number of lines or columns from the host.
constexpr int kMeasuredLimit = 1000;  // For a number from a length and a pitch.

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


/// The width of 80 characters with 10 in one inch.
constexpr int kUsualWidth = 8 * kInch;

/// Return the size of the area that all pages of a job need. Thus all pages
/// have the same scale, and short jobs look the same as long ones.
PaperSize used_area(const std::vector<PrintPage>& pages) {
  PaperSize out{kUsualWidth, 1};
  for (const PrintPage& page : pages) {
    out.height = std::max(out.height, page.paper.height);
    for (const PrintRun& run : page.runs) {
      out.width = std::max(out.width, run.x + run.pitch * static_cast<int>(run.text.size()));
      out.height = std::max(out.height, run.y + run.height);
    }
  }
  return out;
}

}  // namespace

bool is_better_in_landscape(const std::vector<PrintPage>& pages, const PageSetup& setup) {
  const PaperSize area = used_area(pages);
  // The scale is the smaller one of the two directions.
  const auto scale = [&](bool landscape) {
    const PaperSize paper = setup.paper.landscape(landscape);
    const PrintPage empty = PrintGrid::make(setup, paper, 0, 0).page();
    return std::min({1.0, (paper.width - 2.0 * empty.left) / area.width, (paper.height - 2.0 * empty.top) / area.height});
  };
  return area.width > kUsualWidth && scale(true) > scale(false);
}

std::vector<PrintPage> fit_pages(const std::vector<PrintPage>& pages, const PageSetup& setup, PaperSize paper) {
  if (paper.continuous) {
    return pages;
  }
  const PrintPage empty = PrintGrid::make(setup, paper, 0, 0).page();
  const PaperSize area = used_area(pages);
  const int width = area.width, height = area.height;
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
  paper_ = {0, 0};
  drawer_ = indent_ = 0;
  spacing_ = 2;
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
  across_.reset();
  tabs_ = std::move(tabs);
  use_width(valid(columns, 1, kLimit, options_.columns), left);
}

/// Use a length of a line and a left margin, in columns.
void HostPages::use_width(int columns, int left) {
  const bool at_start = column_ == left_ && layers_.empty();
  columns_ = columns;
  left_ = valid(left, 1, columns_, 1);
  column_ = at_start ? left_ : std::max(column_, left_);
}

void HostPages::set_vertical(int lines, int top, int bottom, std::vector<int> tabs) {
  down_.reset();
  vertical_tabs_ = std::move(tabs);
  use_height(valid(lines, 1, kLimit, options_.lines), top, bottom);
}

/// Use a length of a page and its margins, in lines.
void HostPages::use_height(int lines, int top, int bottom) {
  const bool at_top = line_ == top_;
  lines_ = lines;
  top_ = valid(top, 1, lines_, 1);
  bottom_ = valid(bottom, top_, lines_, lines_);
  // The paper is at the top of the form, thus it is at the new top margin.
  if (at_top && line_ != top_ && layers_.empty() && page_.runs.empty()) {
    start_page(top_);
  }
}

void HostPages::set_page_size(PaperSize paper) {
  paper_ = paper;
  across_ = across_.value_or(Margins{0, 0});
  down_ = down_.value_or(Margins{0, 0});
  measure_width();
  measure_height();
}

void HostPages::set_horizontal_margins(int left, int right) {
  across_ = Margins{left, right};
  measure_width();
}

void HostPages::set_vertical_margins(int top, int bottom) {
  down_ = Margins{top, bottom};
  measure_height();
}

/// Calculate the columns again after a change of the margins or the pitch.
void HostPages::measure_width() {
  if (across_) {
    const int end = across_->last > 0 ? across_->last : paper_.width;
    use_width(end > 0 ? std::clamp(end / pitch_, 1, kMeasuredLimit) : columns_, across_->first / pitch_ + 1);
  }
}

/// Calculate the lines again after a change of the margins or the line height.
void HostPages::measure_height() {
  if (down_) {
    use_height(paper_.height > 0 ? std::clamp(paper_.height / height_, 1, kMeasuredLimit) : lines_,
               (down_->first + height_ / 2) / height_, down_->last / height_);
  }
}

void HostPages::set_pitch(int pitch) {
  const int wanted = pitch > 0 ? pitch : kInch / std::max(options_.characters_per_inch, 1);
  if (wanted != pitch_) {
    finish_line();
    // The next character starts where the last one ended.
    x_ += (column_ - 1) * (pitch_ - wanted);
    pitch_ = wanted;
    measure_width();
  }
}

void HostPages::set_line_height(int height) {
  const int wanted = height > 0 ? height : kInch / std::max(options_.lines_per_inch, 1);
  if (wanted != height_) {
    finish_line();
    // The bottom of the line does not move after the first characters.
    y_ = page_.runs.empty() ? (line_ - 1) * wanted : std::max(y_ + height_ - wanted, 0);
    height_ = wanted;
    if (down_) {
      // The page has a length in inches, thus the paper gives the line number.
      line_ = y_ / height_ + 1;
    }
    measure_height();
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
  half_ = false;
  y_ = (line - 1) * height_;
}

void HostPages::new_line() {
  carriage_return();
  const int lines = (spacing_ + (half_ ? 1 : 0)) / 2;
  move_down(lines);
  half_ = (spacing_ + (half_ ? 1 : 0)) % 2 != 0;
  y_ += (spacing_ - 2 * lines) * height_ / 2;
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

void HostPages::move_left(int distance) {
  finish_line();
  x_ = std::max(x_ - distance, (1 - column_) * pitch_);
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

void HostPages::put(char32_t character, bool wide) {
  if (line_full() || (wide && column_ == columns_ && columns_ > 1)) {
    new_line();
  }
  settle();
  const bool visible = !is_plain_space(character, style);
  const auto column = static_cast<std::size_t>(column_ - 1);
  // A space does not remove a character from the paper.
  if (visible || layers_.empty() || layers_.front().size() <= column || layers_.front()[column].character == 0) {
    set_cell(column, {character, style, wide});
  }
  output_ = true;
  has_text_ = has_text_ || visible;
  column_ += wide ? 2 : 1;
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
      const std::size_t step = first.wide ? 2 : 1;
      for (std::size_t at = column; at < layer.size(); at += step) {
        const Cell& cell = layer[at];
        if (cell.character == 0 || cell.wide != first.wide || !(cell.style == first.style)) {
          break;
        }
        text.push_back(cell.character);
        if (!is_plain_space(cell.character, cell.style)) {
          length = text.size();
        }
      }
      text.resize(length);
      page_with_form().runs.push_back({x_ + static_cast<int>(column) * pitch_, y_ + shift_, pitch_ * static_cast<int>(step), height_, first.style, text, {}, first.wide});
      column += length * step;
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
