// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the printed pages and of their outputs.
#include "openpcomm/pdf_output.h"
#include "openpcomm/print_layout.h"
#include "openpcomm/print_page.h"
#include "openpcomm/profile.h"
#include "openpcomm/screen_text.h"
#include "host_script.h"
#include "test.h"

using namespace openpcomm;

namespace {

/// Return a screen that shows a text.
ScreenText screen_with(const std::string& text) {
  ScreenText out(24, 80);
  out.write(Bytes(text.begin(), text.end()));
  return out;
}

/// Return copies of a screen.
std::vector<PrintScreen> copies(const Screen& screen, std::size_t count) {
  return std::vector<PrintScreen>(count, PrintScreen(screen, Appearance::default_colors()));
}

/// Return the text of pages.
std::string text_of(std::vector<PrintPage> pages) { return TextOutput().write({"Test", std::move(pages)}); }

/// Return the number of times that a part is in a text.
int count_of(const std::string& text, const std::string& part) {
  int out = 0;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
    ++out;
  }
  return out;
}

/// Add a number with the high byte first.
void put(Bytes& out, std::uint32_t value, int bytes) {
  while (bytes-- > 0) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * bytes)));
  }
}

/// Make a small TrueType font. Glyph 1 is the letter A, glyph 2 has glyph 3
/// as a part and is the letter with the number 0x416.
/// @param license  The license data.
Bytes small_font(int license) {
  std::vector<std::pair<std::string, Bytes>> tables;
  Bytes os2(10), cmap, glyf, head(54), hhea(36), hmtx, loca, maxp(6);
  os2[9] = static_cast<std::uint8_t>(license);
  // Format 4 with the segments 0x41, 0x416 and 0xffff.
  for (const int value : {0, 1, 3, 1, 0, 12, 4, 40, 0, 6, 0, 0, 0, 0x41, 0x416, 0xffff, 0, 0x41, 0x416, 0xffff, 1 - 0x41,
                          2 - 0x416, 1, 0, 0, 0}) {
    append16(cmap, value);
  }
  const Bytes simple(12, 7);
  append(glyf, simple);
  append(glyf, Bytes{0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0});
  append(glyf, simple);
  for (const int place : {0, 0, 6, 14, 20}) {
    append16(loca, place);
  }
  head[18] = 2048 >> 8;
  hhea[35] = 1;
  append16(hmtx, 1229);
  append16(hmtx, 0);
  maxp[5] = 4;
  tables = {{"OS/2", os2}, {"cmap", cmap}, {"glyf", glyf}, {"head", head}, {"hhea", hhea}, {"hmtx", hmtx}, {"loca", loca}, {"maxp", maxp}};
  Bytes out;
  put(out, 0x00010000, 4);
  put(out, static_cast<std::uint32_t>(tables.size()), 2);
  put(out, 0, 2);
  put(out, 0, 4);
  std::uint32_t at = static_cast<std::uint32_t>(12 + 16 * tables.size());
  for (const auto& [name, data] : tables) {
    out.insert(out.end(), name.begin(), name.end());
    put(out, 0, 4);
    put(out, at, 4);
    put(out, static_cast<std::uint32_t>(data.size()), 4);
    at += static_cast<std::uint32_t>(data.size());
  }
  for (const auto& [name, data] : tables) {
    append(out, data);
  }
  return out;
}

}  // namespace

TEST(print_grid_sizes) {
  // Letter paper with margins of half an inch is 7.5 by 10 inches.
  PrintGrid grid = PrintGrid::make({}, {}, 80, 0);
  CHECK_EQ(grid.pitch, 7 * kInch / 80 + kInch / 2 / 80);
  CHECK_EQ(grid.columns, 80);
  CHECK_EQ(grid.left, kInch / 2);
  grid = PrintGrid::make({}, PaperSize().landscape(true), 80, 0);
  CHECK_EQ(grid.pitch, kInch / 10);
  CHECK_EQ(grid.height, kInch / 6);
  CHECK_EQ(grid.lines, 45);
  // All 66 lines must be on the page.
  CHECK_EQ(PrintGrid::make({}, {}, 132, 66).lines >= 66, true);
  PageSetup setup;
  setup.characters_per_inch = 10;
  setup.lines_per_inch = 8;
  setup.lines = 60;
  grid = PrintGrid::make(setup, {}, 132, 0);
  CHECK_EQ(grid.columns, 75);
  CHECK_EQ(grid.lines, 60);
  CHECK_EQ(grid.height, kInch / 8);
}

TEST(print_one_screen) {
  const ScreenText screen = screen_with("First\r\n\r\n  Third  line\r\n");
  CHECK_EQ(text_of(print_screens(copies(screen, 1), {}, {})).substr(0, 26), "First\r\n\r\n  Third  line\r\n\r\n");
  PageSetup setup;
  setup.skip_empty = true;
  CHECK_EQ(text_of(print_screens(copies(screen, 1), setup, {})), "First\r\n  Third  line\r\n");
  const std::vector<PrintScreen> block(1, PrintScreen(screen, Block{2, 2, 1, 5}, Appearance::default_colors()));
  CHECK_EQ(text_of(print_screens(block, {}, {})), "Third\r\n");
}

TEST(print_screens_on_pages) {
  const ScreenText screen = screen_with("Screen\r\n");
  PageSetup setup;
  CHECK_EQ(print_screens(copies(screen, 3), setup, {}).size(), 3u);
  for (int on_page = 1; on_page <= PageSetup::kMaxScreens; ++on_page) {
    setup.screens = on_page;
    const auto pages = print_screens(copies(screen, 8), setup, {});
    CHECK_EQ(static_cast<int>(pages.size()), (8 + on_page - 1) / on_page);
    for (const PrintPage& page : pages) {
      for (const PrintRun& run : page.runs) {
        CHECK(run.y + run.height <= page.paper.height - kInch / 2);
      }
    }
  }
  // The user can select lines that are too high for two screens.
  setup.screens = 2;
  setup.lines_per_inch = 3;
  CHECK_EQ(print_screens(copies(screen, 2), setup, {}).size(), 2u);
}

TEST(print_lines_in_text) {
  PrintPage page;
  page.left = page.top = kInch;
  // The second run is on top of the first one, and the last line is lower.
  page.runs = {{kInch, kInch, 144, 240, {}, U"bold"},
               {kInch + 144, kInch, 144, 240, {}, U" x"},
               {kInch + 288, kInch + 720, 144, 240, {}, U"low"}};
  CHECK_EQ(TextOutput().write({"", {page, PrintPage{}, page}}), "boxd\r\n\r\n\r\n  low\r\n\f\fboxd\r\n\r\n\r\n  low\r\n");
}

TEST(print_vt_text) {
  const auto pages = print_pages(PrintText("one\r\n\r\ntwo\ffour"), {}, {});
  CHECK_EQ(text_of(pages), "one\r\n\r\ntwo\r\n\ffour\r\n");
}

TEST(pdf_file) {
  PrintPage page;
  PrintRun run{kInch, kInch, 144, 240, {}, U"Cost (5) \u20ac\u2500\u0416"};
  run.style.reverse = true;
  run.style.color = 0xff0000;
  page.runs = {run};
  const std::string out = PdfOutput().write({"T\xc3\xa9st", {page, page}});
  CHECK(out.starts_with("%PDF-1.4\n"));
  CHECK(out.ends_with("%%EOF\n"));
  CHECK(out.find("/MediaBox[0 0 612.00 792.00]") != std::string::npos);
  CHECK(out.find("/Title<FEFF005400E900730074>") != std::string::npos);
  CHECK(out.find("/Count 2") != std::string::npos);
  CHECK(out.find("1.000 0.000 0.000 rg") != std::string::npos);
  CHECK(out.find("72.00 708.00 86.40 12.00 re f") != std::string::npos);
  // The line is a rectangle, and the last character is not in the font.
  CHECK(out.find("[<436F7374202835292080>]TJ") != std::string::npos);
  CHECK(out.find("[<3F>]TJ") != std::string::npos);
  // Each place in the table of the objects must be correct.
  const std::size_t table = std::stoul(out.substr(out.rfind("startxref\n") + 10));
  CHECK_EQ(out.substr(table, 5), "xref\n");
  const int objects = std::stoi(out.substr(table + 7));
  CHECK_EQ(count_of(out, " 0 obj\n"), objects - 1);
  for (int i = 1; i < objects; ++i) {
    const std::size_t line = out.find('\n', table + 5) + 1 + 20 * static_cast<std::size_t>(i);
    const std::string object = std::to_string(i) + " 0 obj\n";
    CHECK_EQ(out.substr(std::stoul(out.substr(line, 10)), object.size()), object);
  }
}

TEST(pdf_with_font) {
  const auto font = TrueTypeFont::read(small_font(0));
  CHECK_EQ(font.has_value(), true);
  CHECK_EQ(font->glyph(U'A'), 1);
  CHECK_EQ(font->glyph(0x416), 2);
  CHECK_EQ(font->glyph(U'B'), 0);
  CHECK_EQ(font->width(2), 600);
  // The new font is a correct font. It has the glyph and its part.
  const Bytes subset = font->subset({2});
  CHECK(subset.size() < small_font(0).size() + 20);
  CHECK_EQ(subset[5], 6);
  CHECK_EQ(subset[7], 64);
  CHECK_EQ(subset.size() % 4, 0u);

  PrintPage page;
  page.runs = {{0, 0, 144, 240, {}, U"A\u0416"}};
  const std::string out = PdfOutput(small_font(0)).write({"", {page}});
  CHECK(out.find("[<00010002>]TJ") != std::string::npos);
  CHECK(out.find("1 beginbfchar<0002><0416>endbfchar") != std::string::npos);
  CHECK(out.find("/FontFile2") != std::string::npos);
  // The license of a font can prevent the copy. A file can also be damaged.
  CHECK(PdfOutput(small_font(2)).write({"", {page}}).find("/FontFile2") == std::string::npos);
  CHECK(!TrueTypeFont::read(Bytes(100)).has_value());
  Bytes damaged = small_font(0);
  for (std::size_t i = 0; i < damaged.size(); ++i) {
    Bytes copy = damaged;
    copy[i] = 0xff;
    PdfOutput(std::move(copy)).write({"", {page}});
    PdfOutput(Bytes(damaged.begin(), damaged.begin() + static_cast<std::ptrdiff_t>(i))).write({"", {page}});
  }
}

TEST(pdf_with_two_byte_characters) {
  // The program moves the font to the second place in a collection.
  Bytes collection = test::bytes("'ttcf' 00 01 00 00 00 00 00 01 00 00 00 10");
  Bytes font = small_font(0);
  for (std::size_t entry = 12; entry < 12 + 16 * static_cast<std::size_t>(font[5]); entry += 16) {
    const int at = font[entry + 10] << 8 | font[entry + 11];
    font[entry + 10] = static_cast<std::uint8_t>((at + 16) >> 8);
    font[entry + 11] = static_cast<std::uint8_t>(at + 16);
  }
  append(collection, font);
  CHECK_EQ(TrueTypeFont::read(collection)->glyph(0x416), 2);

  // The fonts of the reader show the characters that the font does not have.
  PrintPage page;
  page.runs = {{0, 0, 144, 240, {}, U"A"}, {144, 0, 288, 240, {}, U"\u3042\u6f22", {}, true}, {720, 0, 144, 240, {}, U"\uff71"}};
  const std::string japanese = PdfOutput(collection, 939).write({"", {page}});
  CHECK(japanese.find("[<0001>]TJ") != std::string::npos);
  CHECK(japanese.find("/A 12.00 Tf") != std::string::npos);
  CHECK(japanese.find("<3042>") != std::string::npos);
  CHECK(japanese.find("<FF71>") != std::string::npos);
  CHECK(japanese.find("UniJIS-UTF16-H") != std::string::npos);
  CHECK(PdfOutput({}, 1388).write({"", {page}}).find("UniGB-UTF16-H") != std::string::npos);
  CHECK(PdfOutput({}, 937).write({"", {page}}).find("UniCNS-UTF16-H") != std::string::npos);
  CHECK(PdfOutput({}, 933).write({"", {page}}).find("UniKS-UTF16-H") != std::string::npos);
  // The text has each wide character one time, and the next one at its place.
  CHECK_EQ(TextOutput().write({"", {page}}), "A\xe3\x81\x82\xe6\xbc\xa2\xef\xbd\xb1\r\n");
}

TEST(pdf_picture) {
  PrintPicture picture;
  picture.columns = 4;
  picture.rows = 2;
  picture.pixels = {0, 0, 0, 0xff, 0, 0xff, 0, 0};
  const PrintPage page = print_picture(picture, {}, {}, 2);
  CHECK_EQ(page.pictures[0].width, 15 * kInch / 4);
  CHECK_EQ(page.pictures[0].height, 15 * kInch / 8);
  const std::string out = PdfOutput().write({"", {page}});
  CHECK(out.find("/Width 4/Height 2/BitsPerComponent 8/ColorSpace[/Indexed/DeviceRGB 1<0000000000FF>]") != std::string::npos);
  CHECK(out.find(std::string("stream\n\xfe\0\4\1\0\1\0\0\x80\nendstream", 26)) != std::string::npos);
  CHECK(out.find("q 270.00 0 0 135.00 36.00 621.00 cm /P0 Do Q") != std::string::npos);
  CHECK_EQ(text_of({page}), "");
}

TEST(print_settings_in_profile) {
  Profile profile;
  PrintSettings& print = profile.print;
  print.target = PrintSettings::Target::Pdf;
  print.printer = "Office";
  print.file = "C:\\out.pdf";
  print.definition = "pcl5.def";
  print.append = print.ask = true;
  print.on_white = false;
  print.divisor = 3;
  print.page = {Paper::find("A4"), true, 250, "Terminal", 12, 8, 132, 60, 4, true, true};
  IniFile file;
  profile.write(file);
  CHECK(Profile::read(IniFile(file.text())) == profile);
  CHECK_EQ(file.get("OpenPCOMM", "PrintPaper", ""), "A4");
  CHECK_EQ(print.page.paper.width, 11906);
  const auto bad = Profile::read(IniFile("[OpenPCOMM]\nPrintTo=X\nPrintScreens=0\nPrintCPI=41\nPrintPaper=X\nPrintLPI=a\n"));
  CHECK(bad == Profile{});
}
