// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/print_text.h"

#include "openpcomm/utf8.h"
#include "test.h"

using namespace openpcomm;

namespace {

/// Return the pages as one text: a line ends with $ and a page with #.
std::string layout(std::string_view text, int columns = 80, int rows = 66) {
  std::string out;
  for (const auto& page : PrintText(text).pages(columns, rows)) {
    for (const std::u32string& line : page) {
      for (const char32_t c : line) {
        append_utf8(out, c);
      }
      out += '$';
    }
    out += '#';
  }
  return out;
}

}  // namespace

TEST(print_text_controls) {
  CHECK_EQ(layout(""), "");
  CHECK_EQ(layout("one\r\ntwo"), "one$two$#");
  CHECK_EQ(layout("one\ntwo\n"), "one$two$#");
  CHECK_EQ(layout("a\tb\bc\rx"), "x       c$#");
  CHECK_EQ(layout("bold\rbold\n    _\r\n"), "bold$    _$#");
  CHECK_EQ(layout("\xc3\xa9\xe2\x94\x80\n"), "\xc3\xa9\xe2\x94\x80$#");
}

TEST(print_text_sequences) {
  CHECK_EQ(layout("\x1b[0;1ma\x1b(Bb\x1b#5c\x1b" "Ed"), "abcd$#");
  CHECK_EQ(layout("a\x1bPq#0~\x1b\\b\x1b]0;t\ac\xc2\x9b" "4wd"), "abcd$#");
  CHECK_EQ(layout("a\x1b[12"), "a$#");
}

TEST(print_text_pages) {
  CHECK_EQ(layout("a\fb\f"), "a$#b$#");
  CHECK_EQ(layout("\fa"), "a$#");
  CHECK_EQ(layout("a\n\f\fb"), "a$##b$#");
  CHECK_EQ(layout("1\n2\n3\n", 80, 2), "1$2$#3$#");
  CHECK_EQ(layout("abcdefg\n", 3, 2), "abc$def$#g$#");
  CHECK_EQ(PrintText("abc\nabcdef\fa").width(), 6);
}

TEST(print_job_ends) {
  PrintJob job;
  PrintJob::Clock::time_point now{};
  CHECK(!job.take(now + std::chrono::hours(1)));
  job.add("one ", now);
  now += std::chrono::seconds(2);
  CHECK(!job.take(now));
  job.add("two", now);
  CHECK(!job.take(now + std::chrono::seconds(2)));
  CHECK_EQ(job.take(now + PrintJob::kQuietTime).value_or(""), "one two");
  CHECK_EQ(job.take_all(), "");
  // A job that is too large goes to the printer in parts.
  job.add(std::string(PrintJob::kMaxSize, 'x'), now);
  CHECK(job.take(now).has_value());
}
