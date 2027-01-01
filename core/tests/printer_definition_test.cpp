// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_definition.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "host_script.h"
#include "openpcomm/host_pages.h"
#include "openpcomm/printer3270.h"
#include "test.h"

using namespace openpcomm;

namespace {

/// A printer with few functions.
const std::string kSimple =
    "BEGIN_MACROS\n"
    "ESC EQU 1B        /* Escape */\n"
    "P10 EQU 18 P\n"
    "P17 EQU 018 15\n"
    "END_MACROS\n"
    "START_JOB=ESC @   /* More than\n one line */\n"
    "END_JOB=ESC,\n  @\n"
    "SET_10_CHARACTERS_PER_INCH=P10\n"
    "SET_17_CHARACTERS_PER_INCH = P17\n"
    "SET_6_LINES_PER_INCH=ESC 6\n"
    "SET_8_LINES_PER_INCH=ESC 8\n"
    "START_HIGHLIGHT_INTENSE=ESC E\n"
    "END_HIGHLIGHT_INTENSE=ESC F\n";

/// Return a page with one line of text.
PrintPage page_with(const std::u32string& text, int x = 0, int y = 0) {
  PrintPage page;
  PrintRun run;
  run.x = x;
  run.y = y;
  run.text = text;
  page.runs.push_back(run);
  return page;
}

/// Return the bytes for a job as text. ESC is a dollar sign.
std::string output(const PrinterDefinition& definition, const std::vector<PrintPage>& pages, bool landscape = false) {
  std::string out = DefinitionOutput(definition, landscape).write({"", pages});
  std::ranges::replace(out, '\x1b', '$');
  return out;
}

}  // namespace

TEST(definition_file_has_macros_and_codes) {
  const PrinterDefinition file(kSimple);
  CHECK_EQ(file.problem(), "");
  CHECK_EQ(file.code("START_JOB"), (Bytes{0x1b, '@'}));
  CHECK_EQ(file.code("END_JOB"), (Bytes{0x1b, '@'}));
  // Two digits are hexadecimal, and three digits are decimal.
  CHECK_EQ(file.code("SET_10_CHARACTERS_PER_INCH"), (Bytes{0x18, 'P'}));
  CHECK_EQ(file.code("SET_17_CHARACTERS_PER_INCH"), (Bytes{18, 0x15}));
  CHECK(!file.has("SELECT_DRAWER1"));
  const auto pitches = file.sizes("_CHARACTERS_PER_INCH");
  CHECK(pitches.size() == 2 && pitches.contains(84) && pitches.contains(144));
}

TEST(definition_file_has_parameters) {
  const PrinterDefinition file(
      "SET_PAGE_LENGTH=C value\nSET_VARIABLE_LINE_DENSITY=decimal-characters D\nFORWARD_HORIZONTAL_SKIP=word-value(LH)\n"
      "FORWARD_VERTICAL_STEP_FEED=word-value(HL)\nHORIZONTAL_PEL=120\nVERTICAL_PEL=48\n");
  CHECK_EQ(file.code("SET_PAGE_LENGTH", 66), (Bytes{'C', 66}));
  CHECK_EQ(file.code("SET_VARIABLE_LINE_DENSITY", 12), (Bytes{'1', '2', 'D'}));
  CHECK_EQ(file.code("FORWARD_HORIZONTAL_SKIP", 0x102), (Bytes{2, 1}));
  CHECK_EQ(file.code("FORWARD_VERTICAL_STEP_FEED", 0x102), (Bytes{1, 2}));
  CHECK_EQ(file.number("HORIZONTAL_PEL", 0), 120);
  CHECK_EQ(file.number("VERTICAL_PEL", 0), 0x48);
  CHECK_EQ(file.number("LINE_SPACING_RATIO", 72), 72);
}

TEST(definition_file_changes_characters) {
  const PrinterDefinition file("A_CAPITAL=B\nE_ACUTE_SMALL=1 2\n9C=L\nAE_DIPTHONG_CAPITAL=A E\nEBCDIC_F1=X Y\nU_DIAERESIS_SMALL=\n");
  CHECK_EQ(file.problem(), "");
  CHECK_EQ(file.character(U'A'), Bytes{'B'});
  CHECK_EQ(file.character(U'é'), (Bytes{'1', '2'}));
  CHECK_EQ(file.character(U'£'), Bytes{'L'});
  CHECK_EQ(file.character(U'Æ'), (Bytes{'A', 'E'}));
  CHECK_EQ(file.character(U'1'), (Bytes{'X', 'Y'}));
  CHECK_EQ(file.character(U'ü'), Bytes{});
  // The other characters have the codes of the code page 850.
  CHECK_EQ(file.character(U'ä'), Bytes{0x84});
  CHECK_EQ(file.character(U'─'), Bytes{0xc4});
  CHECK_EQ(file.character(U'日'), Bytes{'?'});
}

TEST(definition_file_has_errors) {
  CHECK_EQ(PrinterDefinition("\nEND_JOB=XYZ\n").problem(), "Line 2: The value of \"END_JOB\" is not correct.");
  CHECK_EQ(PrinterDefinition("AB EQU 1\n").problem(), "Line 1: The definition of the macro \"AB\" is not correct.");
  CHECK_EQ(PrinterDefinition("/* a\nb */ hello\n").problem(), "Line 2: This line has no \"=\" and no \"EQU\".");
  CHECK(!PrinterDefinition("").problem().empty());
  CHECK(!PrinterDefinition("%PDF-1.4\n").problem().empty());
  // The program does not use this field.
  CHECK_EQ(PrinterDefinition("PRINTER_ID=UNKNOWN WORDS\n").problem(), "");
}

TEST(definition_output_moves_with_usual_codes) {
  const PrinterDefinition file(kSimple);
  PrintPage page = page_with(U"ONE");
  page.runs.push_back(page_with(U"TWO", 5 * 144, 240).runs[0]);
  page.runs.back().style.bold = true;
  page.runs.push_back(page_with(U"3", 0, 480).runs[0]);
  page.runs.back().height = 180;
  CHECK_EQ(output(file, {page, page_with(U"NEXT")}),
           "$@$6\x18PONE\n  $ETWO$F$8\n\r3\f"
           "$6NEXT\f$@");
  // The width of these characters is between two sizes of the printer.
  PrintPage small = page_with(U"AB", 200);
  small.left = 100;
  small.runs[0].pitch = 100;
  small.runs.push_back(small.runs[0]);
  small.runs[1].x = 400;
  CHECK_EQ(output(file, {small}), "$@$6\x12\x15 ABAB\f$@");
}

TEST(definition_output_uses_exact_steps) {
  const PrinterDefinition file(
      "LINE_SPACING_RATIO=072\nSET_VARIABLE_LINE_DENSITY=[ decimal ]\nHORIZONTAL_PEL=120\nVERTICAL_PEL=216\n"
      "FORWARD_HORIZONTAL_SKIP=< decimal >\nFORWARD_VERTICAL_STEP_FEED={ decimal }\nFORM_FEED_AT_END_OF_JOB=NONE\n"
      "PAGE_LENGTH_TYPE?=INCH\nSET_PAGE_LENGTH=( decimal )\nSELECT_DRAWER2=! 2\nSET_LANDSCAPELEFT_ORIENT=L\nSET_PORTRAIT_ORIENT=P\n");
  PrintPage page = page_with(U"A", 72 + 144, 300);
  page.drawer = 2;
  CHECK_EQ(output(file, {page}, true), "L!2[12](11)\n{9} <6>A");
  CHECK_EQ(output(file, {page_with(U"A")}), "P[12](11)A");
}

TEST(definition_output_keeps_margins_on_sheets) {
  const PrinterDefinition file(
      "SET_LANDSCAPELEFT_ORIENT=L\nSET_10_CHARACTERS_PER_INCH=C\nSET_6_LINES_PER_INCH=D\nVERTICAL_PEL=10\n"
      "FORWARD_VERTICAL_STEP_FEED={ decimal }\n");
  PrintPage page = page_with(U"A", 288, 720);
  page.left = page.top = 288;
  // The places of the lines do not change with the height of a line.
  page.runs[0].height = 200;
  CHECK_EQ(output(file, {page}), "DC\n\n\n  A\f");
  page.runs[0].y = 864;
  CHECK_EQ(output(file, {page}), "DC\n\n\n{1}  A\f");
}

TEST(definition_output_sends_data_of_the_host) {
  const PrinterDefinition file(kSimple);
  Printer3270 printer({});
  printer.receive_scs(test::bytes("\"A\" 35 03 1b 26 27 \"B\""));
  printer.end_job(true);
  const auto job = printer.take_job();
  CHECK(job.has_value());
  CHECK_EQ(output(file, job->pages), "$@$6\x18PA$&'B\f$@");
}

TEST(definition_output_is_correct_without_sizes) {
  // A page without text comes first, and the height of a line is not correct.
  PrintPage page = page_with(U"A", 0, 3);
  page.runs[0].height = 0;
  CHECK_EQ(output(PrinterDefinition("SET_PAGE_LENGTH=( decimal )\n"), {PrintPage{}, page}), "(66)\f\n\n\nA\f");
}

TEST(definition_file_selects_sheets_or_forms) {
  CHECK(!PrinterDefinition(kSimple).has_sheets());
  CHECK(PrinterDefinition("SET_LANDSCAPELEFT_ORIENT=L\n").has_sheets());
  // The pages of the host keep their sizes on continuous forms.
  PrintPage page = page_with(U"A");
  page.paper.width = 20 * kInch;
  CHECK_EQ(fit_pages({page}, {}, {kInch * 8, kInch * 11, true})[0].runs[0].pitch, 144);
  CHECK(fit_pages({page}, {}, {kInch * 8, kInch * 11, false})[0].runs[0].pitch < 144);
}

TEST(definition_files_of_the_program_are_correct) {
  int count = 0;
  for (const auto& entry : std::filesystem::directory_iterator(OPENPCOMM_PRINTERS)) {
    std::ifstream in(entry.path());
    const PrinterDefinition file(std::string(std::istreambuf_iterator<char>(in), {}));
    test::equal(file.problem(), std::string(), "no error", entry.path().filename().string().c_str(), 0);
    CHECK(file.has("START_JOB") && file.has("START_HIGHLIGHT_UNDERLINE") && file.has("SET_VARIABLE_LINE_DENSITY"));
    CHECK(file.sizes("_CHARACTERS_PER_INCH").size() >= 3);
    ++count;
  }
  CHECK(count >= 2);
}
