// SPDX-License-Identifier: AGPL-3.0-only
// The paper of a host printer: a host program moves the print position and
// prints characters. The result is the pages of a job.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/print_layout.h"
#include "openpcomm/print_page.h"

namespace openpcomm {

/// The settings for the print jobs of a host.
struct HostPrintOptions {
  // The form that a job has until the host selects a different one.
  int lines = 66;
  int columns = 132;
  int characters_per_inch = 10;
  int lines_per_inch = 6;
  // These settings are for 3270 data.
  bool skip_null_lines = true;     ///< A line without data in a print field uses no paper.
  bool nulls_as_spaces = false;    ///< Empty positions at the end of a line also move the print position.
  bool form_feed_anywhere = true;  ///< Else a form feed operates only at the start of a line.
  bool form_feed_uses_position = true;  ///< The position of a form feed prints as a space.
  bool new_line_at_end = false;  ///< A CR or an NL after a full line comes after an automatic new line.
  // These settings are for all jobs.
  bool ignore_first_form_feed = true;  ///< A form feed at the start of a job has no function.
  bool ascii_transparent = true;  ///< Transparent data has codes for the printer. Else it is EBCDIC text.
  bool auto_orient = true;  ///< A wide job prints on landscape paper.
  int end_seconds = 0;   ///< The time without data that ends a job, or 0.
  int join_seconds = 0;  ///< Jobs with less time between them are one job.

  bool operator==(const HostPrintOptions&) const = default;
};

/// A print job of a host.
struct HostJob {
  /// The pages with the sizes that the host selects. The paper of a page is
  /// the form of the host. Use fit_pages() for the pages on real paper.
  std::vector<PrintPage> pages;
  /// The data for the printer, if the job has no text. Then there are no pages.
  Bytes raw;
};

/// Return the pages of a job on real paper. A page that is too large becomes
/// smaller.
/// @param pages  The pages of the host.
/// @param setup  The page setup. It gives the margin and the use of colors.
/// @param paper  The paper of the output.
std::vector<PrintPage> fit_pages(const std::vector<PrintPage>& pages, const PageSetup& setup, PaperSize paper);

/// Return true if a job has more than 80 usual characters in one line, and if
/// its text is larger on landscape paper.
/// @param pages  The pages of the host.
/// @param setup  The page setup. It gives the paper and the margin.
bool is_better_in_landscape(const std::vector<PrintPage>& pages, const PageSetup& setup);

/// Makes pages from the movements of a print head. Columns and lines start
/// with the number 1.
class HostPages {
 public:
  /// @param options  The settings. They must live longer than the object.
  explicit HostPages(const HostPrintOptions& options) : options_(options) { reset(); }

  /// Go back to the state before the first job.
  void reset();
  /// Return the form to its initial values.
  void reset_form();
  /// Return the pages since the last call, and start at the top of a page.
  /// The form does not change.
  HostJob take();
  /// Return true if the job has something to print.
  bool has_output() const { return output_; }

  /// Set the length of a line and the left margin. 0 selects the initial value.
  /// @param columns  The number of characters in a line.
  /// @param left     The column of the left margin.
  /// @param tabs     The columns of the tab stops.
  void set_horizontal(int columns, int left, std::vector<int> tabs);
  /// Set the length of a page and the margins. 0 selects the initial value.
  /// @param lines   The number of lines on a page.
  /// @param top     The first line.
  /// @param bottom  The last line.
  /// @param tabs    The lines of the tab stops. The first 11 are also the
  ///                channels 2 to 12. The value 0 is an empty channel.
  void set_vertical(int lines, int top, int bottom, std::vector<int> tabs);
  /// Set only the tab stops of a line.
  void set_tabs(std::vector<int> tabs) { tabs_ = std::move(tabs); }
  /// Set the width of a character, in 1/1440 inch. 0 selects the initial value.
  void set_pitch(int pitch);
  /// Set the distance between two lines, in 1/1440 inch. 0 selects the initial value.
  void set_line_height(int height);
  /// Set the size of a page, in 1/1440 inch. It also gives the length of a
  /// line and of a page, until set_horizontal() or set_vertical() changes them.
  void set_page_size(PaperSize paper);
  /// Set the margins as distances from the left side of the page.
  /// @param left   The left margin, in 1/1440 inch.
  /// @param right  The end of the lines, or 0 for the side of the page.
  void set_horizontal_margins(int left, int right);
  /// Set the margins as distances from the top of the page.
  /// @param top     The bottom of the first line, in 1/1440 inch.
  /// @param bottom  The bottom of the last line, or 0 for the end of the page.
  void set_vertical_margins(int top, int bottom);
  /// Set the paper drawer for the next pages. 0 is the usual one.
  void set_drawer(int drawer) { drawer_ = drawer; }
  /// Set the distance that a new line moves the paper.
  /// @param count  The number of half lines. 2 is the usual distance.
  void set_half_lines(int count) { spacing_ = count > 0 ? count : 2; }

  int pitch() const { return pitch_; }
  int line_height() const { return height_; }
  int column() const { return column_; }
  int line() const { return line_; }
  int columns() const { return columns_; }
  int lines() const { return lines_; }
  const std::vector<int>& tabs() const { return tabs_; }

  /// The appearance of the next characters.
  PrintStyle style;

  /// Print a character. After a full line, it goes on the next line.
  /// @param character  The character.
  /// @param wide       True if the character uses two columns.
  void put(char32_t character, bool wide = false);
  /// Send data to the printer without a change.
  /// @param data  The data. The print position moves one column for each byte.
  void put_data(ByteView data);

  void carriage_return() { column_ = left_; restart_line(); }
  void line_feed() { move_down(1); }
  void new_line();
  /// Move the print position to the left by a part of a character.
  /// @param distance  The distance in 1/1440 inch.
  void move_left(int distance);
  void backspace() { column_ = column_ > 1 ? column_ - 1 : 1; }
  /// Go to the next tab stop. Without one, print a space.
  void tab();
  /// Go to the next vertical tab stop. Without one, go to the next line.
  void vertical_tab();
  /// Go to the line of a channel, on this page or on the next one.
  /// @param channel  A number from 1 to 12.
  void skip_to_channel(int channel);
  /// Go to the start of the next page.
  void form_feed();
  /// Go to a column of this line.
  void to_column(int column);
  /// Go to a line. A line above the current one is on the next page.
  void to_line(int line);
  /// Move the next characters up or down in the line.
  /// @param distance  The distance in 1/1440 inch. A positive number is down.
  void shift(int distance);
  /// Move each new line to the next tab stop, one more than before.
  void indent();
  /// Set the number of tab stops that a new line moves.
  void set_indent(int stops) { indent_ = stops; }
  /// Draw a line below the word before the print position.
  void underline_word();
  /// Return true if the line is full, and the next character goes on a new one.
  bool line_full() const { return column_ > columns_; }

 private:
  /// A printed character. The value 0 is a place without one.
  struct Cell {
    char32_t character = 0;
    PrintStyle style{};
    bool wide = false;  ///< True if the character also uses the next place.
  };
  using Layer = std::vector<Cell>;

  void restart_line();
  void use_width(int columns, int left);
  void use_height(int lines, int top, int bottom);
  void measure_width();
  void measure_height();
  void move_down(int lines);
  void settle();
  void start_page(int line);
  void finish_line();
  void finish_page();
  PrintPage& page_with_form();
  void set_cell(std::size_t column, const Cell& cell);

  const HostPrintOptions& options_;
  int columns_ = 0, left_ = 1, lines_ = 0, top_ = 1, bottom_ = 0;
  std::vector<int> tabs_, vertical_tabs_;
  int pitch_ = 0, height_ = 0;
  PaperSize paper_{0, 0};
  int drawer_ = 0;
  /// The margins in 1/1440 inch, if the host gives them in this unit.
  struct Margins {
    int first, last;
  };
  std::optional<Margins> across_, down_;
  int spacing_ = 2;    ///< The half lines of a new line.
  bool half_ = false;  ///< The print position is a half line below the line.
  int indent_ = 0;

  int column_ = 1, line_ = 1;
  int x_ = 0;      ///< The left side of column 1 with the current pitch.
  int y_ = 0;      ///< The top of the current line.
  int shift_ = 0;  ///< The distance of the characters from the top of the line.
  /// The characters of the line. Each character that prints on top of a
  /// different one goes to the next layer.
  std::vector<Layer> layers_;
  PrintPage page_;
  std::vector<PrintPage> pages_;
  Bytes raw_;
  bool output_ = false;     ///< The job has characters or data.
  bool has_text_ = false;
  bool started_ = false;    ///< The job moved the paper.
};

}  // namespace openpcomm
