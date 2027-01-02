// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the symbols and the graphics that a 3270 host sends. The formats
// are in GA23-0059 (Load Programmed Symbols) and GA18-2261 (the 3179 G
// terminal).
#include "openpcomm/graphics3270.h"
#include "openpcomm/print_layout.h"
#include "openpcomm/profile.h"

#include "picture_file.h"
#include "terminal3270_tester.h"
#include "test.h"

using namespace openpcomm;
using test::at;
using test::bytes;
using test::Tester;

namespace {

/// Add a length to structured fields and make a command of them.
/// @param fields  Each field, from its type.
Bytes structured(std::initializer_list<Bytes> fields) {
  Bytes out{0xf3};
  for (const Bytes& field : fields) {
    append16(out, static_cast<int>(field.size()) + 2);
    append(out, field);
  }
  return out;
}

/// Make an Object Picture field with one segment.
/// @param orders  The orders in the notation of the scripts.
Bytes segment(const std::string& orders) {
  const Bytes data = bytes(orders);
  Bytes out = bytes("0f 10 00 c0 00 70 0c 00 00 00 01 00 00");
  append16(out, static_cast<int>(data.size()));
  append(out, Bytes(4));
  append(out, data);
  return out;
}

/// Make an Object Control field with one procedure.
Bytes procedure(const std::string& instructions) {
  const Bytes data = bytes(instructions);
  Bytes out = bytes("0f 11 00 c0 00 30 0a 00 00 00 01 00 00");
  append16(out, static_cast<int>(data.size()));
  append(out, Bytes(2));
  append(out, data);
  return out;
}

/// A terminal with functions for graphics.
struct GraphicsTester : Tester {
  using Tester::Tester;

  /// Draw a segment.
  CommandResult draw(const std::string& orders) { return terminal.receive(structured({segment(orders)})); }
  CommandResult control(const std::string& instructions) {
    return terminal.receive(structured({procedure(instructions)}));
  }
  /// Return the color at a point of the host.
  int color(int x, int y) {
    Graphics3270& graphics = terminal.active_screen().graphics();
    return graphics.color_at(graphics.size().columns / 2 + x, graphics.size().rows / 2 - 1 - y);
  }
  /// Return the number of pixels with a color.
  int count() {
    Graphics3270& graphics = terminal.active_screen().graphics();
    int out = 0;
    for (int y = 0; y < graphics.size().rows; ++y) {
      for (int x = 0; x < graphics.size().columns; ++x) {
        out += graphics.color_at(x, y) != 0 ? 1 : 0;
      }
    }
    return out;
  }
  /// Compare the graphics with an approved picture.
  bool matches(const std::string& name) {
    const Graphics3270& graphics = terminal.active_screen().graphics();
    return test::matches_picture(
        graphics.size(), [&](int x, int y) { return static_cast<std::uint32_t>(graphics.color_at(x, y)); }, name);
  }
  /// Return the pixels of a cell, for each row: # for ink, . for paper, and
  /// the number of a color.
  std::vector<std::string> cell(int position) const {
    const CellPicture picture = terminal.picture(position);
    std::vector<std::string> out;
    for (int row = 0; row < picture.rows; ++row) {
      std::string& line = out.emplace_back();
      for (int column = 0; column < picture.columns; ++column) {
        const Color color = picture.at(column, row);
        line += color == kInk ? '#' : color == kPaper ? '.' : static_cast<char>('0' + static_cast<int>(color));
      }
    }
    return out;
  }
};

/// The symbol of the example in GA23-0059, as type 1.
const char* const kSymbol = "10 10 00 00 00 00 80 40 20 10 08 04 02 ff 00 00 00 00 ";

}  // namespace

// ---------------------------------------------------------------------------
// Programmed symbols

TEST(symbols_type_1) {
  GraphicsTester t;
  CHECK(t.host("f3 00 19 06 41 41 41 02 " + std::string(kSymbol)) == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 41 c1 c2 28 43 00 c1") == CommandResult::Done);
  const auto cells = t.cells();
  CHECK(cells[0].picture != 0);
  CHECK(cells[0].character == U' ');
  CHECK(cells[2].picture == 0);
  CHECK(cells[2].character == U'A');
  // The code X'41' has the symbol. The host wrote X'C1', which is empty.
  CHECK(t.cell(0)[3] == ".........");
  CHECK(t.host("f5 c3 28 43 41 41") == CommandResult::Done);
  const auto symbol = t.cell(0);
  CHECK_EQ(symbol.size(), 16u);
  CHECK(symbol[3] == "#........");
  CHECK(symbol[4] == ".#.......");
  CHECK(symbol[10] == ".......#.");
  CHECK(symbol[11] == "#########");
  CHECK(symbol[12] == ".........");
}

TEST(symbols_type_2) {
  // The bits are from the example "Using Comparison Rule 1" in GA23-0059,
  // then the end of the data. The example has X'02FF' in slice pair 7.
  // 0 1 10001 0 10001 0 0 0 1 11000 0 10100 0 1 10010 0 10001 0
  // 1 0 11000 0 10100 1 0 10010 11111 11111 0 0
  GraphicsTester t;
  CHECK(t.host("f3 00 11 06 42 41 41 02 62 88 e1 46 48 ac 29 4b ff 3f") == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 41 41") == CommandResult::Done);
  const auto symbol = t.cell(0);
  CHECK(symbol[3] == "#........");
  CHECK(symbol[4] == ".#.......");
  CHECK(symbol[11] == "#########");
}

TEST(symbols_type_2_rules) {
  // Rule 2 (10): the slices are A0 00 A0, and the other ones are the same as
  // the slice before. Rule 3 (110) has ones as the first reference. A blank
  // symbol is 1110.
  GraphicsTester t;
  // 10 1 1 1010 0 1 0000 0 1 1 1010 0 0 0 0000000 | 110 000000000 | 1110 | 1111
  CHECK(t.host("f3 00 0e 06 42 41 41 02 ba 41 d0 01 80 1d ff") == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 41 41 42 43") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "##.#.....");
  CHECK(t.cell(0)[1] == ".#.#.....");
  CHECK(t.cell(0)[2] == "##.#.....");
  CHECK(t.cell(1)[7] == "#########");
  CHECK(t.cell(2)[7] == ".........");
}

TEST(symbols_type_3_and_5) {
  // A symbol with 3 by 2 pixels, by rows and by columns.
  GraphicsTester t;
  CHECK(t.host("f3 00 0c 06 83 41 41 02 04 00 03 02 b8") == CommandResult::Done);
  CHECK(t.host("f3 00 0c 06 85 41 42 02 04 00 03 02 98") == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 41 41 42") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "#.#......");
  CHECK(t.cell(0)[1] == "##.......");
  CHECK(t.cell(0)[2] == ".........");
  CHECK(t.cell(1)[0] == "#.#......");
  CHECK(t.cell(1)[1] == ".#.......");
}

TEST(symbols_with_colors) {
  // Load a different plane each time into the store 5. Then use the neutral
  // color, and a different one.
  GraphicsTester t;
  const std::string start = "f3 00 0e 06 83 42 41 05 06 00 08 01 00 ";
  CHECK(t.host(start + "01 f0") == CommandResult::Done);
  CHECK(t.host(start + "02 cc") == CommandResult::Done);
  CHECK(t.host(start + "04 aa") == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 42 28 42 f7 41 28 42 f2 41 28 42 f7 28 41 f2 41") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "7351624..");
  CHECK(t.cell(1)[0] == "#######..");
  CHECK(t.cell(2)[0] == "042615377");
  // A color attribute gives the content of all planes.
  CHECK(t.host(start + "f6 ff") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "66666666.");
  // The store 2 has no colors.
  CHECK(t.host("f3 00 0e 06 83 42 41 02 06 00 08 01 00 01 f0") == CommandResult::BadCommand);
}

TEST(symbols_identifiers) {
  GraphicsTester t;
  const std::string first = "f3 00 0c 06 83 41 41 02 04 00 08 01 ff";
  CHECK(t.host(first) == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 41 41") == CommandResult::Done);
  const auto before = t.cells()[0].picture;
  CHECK(t.cell(0)[0] == "########.");
  // The same ID goes to a different store, and the old store keeps its symbols.
  CHECK(t.host("f3 00 0c 06 83 41 41 03 04 00 08 01 80") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "#........");
  CHECK(t.cells()[0].picture != before);
  CHECK(t.host("f3 00 07 06 03 44 41 02") == CommandResult::Done);
  CHECK(t.host("f5 c3 28 43 44 41") == CommandResult::Done);
  CHECK(t.cell(0)[0] == "########.");
  // Clear removes the symbols. X'FF' makes the store free.
  CHECK(t.host("f3 00 07 06 43 44 41 02") == CommandResult::Done);
  CHECK(t.cell(0)[0] == ".........");
  CHECK(t.host("f3 00 07 06 03 ff 41 02") == CommandResult::Done);
  CHECK(t.cells()[0].picture == 0);
  CHECK(t.cells()[0].character == U' ');
}

TEST(symbols_errors) {
  GraphicsTester t;
  for (const char* data : {
           "f3 00 06 06 01 41 41",                      // The store is not there.
           "f3 00 07 06 00 41 41 02",                   // The type 0 is reserved.
           "f3 00 07 06 01 30 41 02",                   // The ID is not valid.
           "f3 00 07 06 01 41 40 02",                   // The code X'40' is always a blank.
           "f3 00 07 06 01 41 41 0c",                   // There is no store with this number.
           "f3 00 08 06 01 41 41 02 00",                // The symbol is not complete.
           "f3 00 0c 06 83 41 41 02 04 00 0a 01 ff",    // The symbol is too wide.
           "f3 00 0d 06 83 41 fe 02 04 00 08 01 ff ff",  // There is no code after X'FE'.
           "f3 00 08 06 02 41 41 02 00",                // The end of the data is missing.
       }) {
    CHECK(t.host(data) == CommandResult::BadCommand);
  }
}

TEST(symbols_query_replies) {
  GraphicsTester t;
  CHECK(t.host("f3 00 07 01 ff 03 00 85") == CommandResult::Replied);
  const Bytes reply = t.reply();
  CHECK(Bytes(reply.begin(), reply.begin() + 14) == bytes("88 00 45 81 85 f2 40 09 10 74 00 00 00 07"));
  // The store 2 is free. The store 5 has colors.
  CHECK(Bytes(reply.begin() + 28, reply.begin() + 35) == bytes("02 80 ff 00 00 00 00"));
  CHECK(Bytes(reply.begin() + 49, reply.begin() + 56) == bytes("05 c0 ff 00 00 00 00"));
  CHECK(t.host("f3 00 07 01 ff 03 00 b0") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 15 81 b0 00 02 00 00 00 ff ff 05 02 00 80 00 05 02 04 80 00"));
  CHECK(t.host("f3 00 07 01 ff 03 00 b1") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 15 81 b1 00 01 00 00 00 ff ff 06 00 06 00 06 01 ff ff ff f0"));
  CHECK(t.host("f3 00 07 01 ff 03 00 b2") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 18 81 b2 00 09 00 07 01 01 02 02 03 03 04 04 05 05 06 06 07 07 08 08"));
  CHECK(t.host("f3 00 07 01 ff 03 00 b4") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 3d 81 b4 00 04 00 01 ff 00 08 00 08 00 00 00 00 00 00 00 01 00 01 00 00 "
                            "00 02 01 00 00 00 00 03 01 01 00 00 00 04 00 00 01 00 00 05 00 01 01 00 "
                            "00 06 01 00 01 00 00 07 01 01 01 00"));
  CHECK(t.host("f3 00 07 01 ff 03 00 a8") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 09 81 a8 02 00 f0 ff ff"));
  CHECK(t.host("f3 00 07 01 ff 03 00 b6") == CommandResult::Replied);
  CHECK_EQ(read16(t.reply(), 1), 19 + 16 + 10 * 11);
  CHECK(t.host("f3 00 07 01 ff 03 00 81") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 17 81 81 01 00 00 50 00 18 01 00 01 00 03 00 04 00 09 09 10 07 80"));
}

// ---------------------------------------------------------------------------
// Vector graphics

TEST(graphics_lines) {
  GraphicsTester t;
  // Red. A line from 0,0 to 5,5, and then to 9,5.
  CHECK(t.draw("0a 02 c1 0c 0000 0000 0005 0005 0009 0005") == CommandResult::Done);
  CHECK_EQ(t.count(), 10);
  CHECK_EQ(t.color(3, 3), 2);
  CHECK_EQ(t.color(9, 5), 2);
  // A new segment starts at 0,0 with the initial color, which is green.
  CHECK(t.draw("81 04 fffd 0000") == CommandResult::Done);
  CHECK_EQ(t.color(-3, 0), 4);
  // Set Current Position, a relative line, and a line at the new position.
  CHECK(t.draw("21 04 0064 0000 a1 04 05 00 00 fb 81 04 006e fffb") == CommandResult::Done);
  CHECK_EQ(t.color(105, -5), 4);
  CHECK_EQ(t.color(110, -5), 4);
  // A cell of the screen shows the picture.
  const auto cells = t.cells();
  CHECK(cells[11 * 80 + 40].picture != 0);
  CHECK(cells[0].picture == 0);
  // The second line starts at the same point.
  CHECK(t.cell(11 * 80 + 40)[15] == "4........");
  CHECK(t.cell(11 * 80 + 40)[12] == "...2.....");
}

TEST(graphics_line_types) {
  GraphicsTester t;
  // A dotted line, a line that does not show, and a thick line.
  CHECK(t.draw("18 01 c1 08 0000 0000 0010 0000") == CommandResult::Done);
  CHECK_EQ(t.count(), 5);
  CHECK(t.draw("18 08 c1 08 0000 0010 0010 0010") == CommandResult::Done);
  CHECK_EQ(t.count(), 5);
  CHECK(t.draw("19 02 c1 08 0000 0020 0009 0020") == CommandResult::Done);
  CHECK_EQ(t.count(), 5 + 22);
  // X'07' is a solid line, and X'00' is the initial value.
  CHECK(t.draw("18 01 18 00 c1 08 0000 0030 0009 0030") == CommandResult::Done);
  CHECK_EQ(t.count(), 5 + 22 + 10);
}

TEST(graphics_mix) {
  GraphicsTester t;
  const std::string line = "c1 08 0000 0000 0009 0000 ";
  CHECK(t.draw("0a 01 " + line) == CommandResult::Done);
  CHECK(t.draw("0c 04 0a 02 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 3);
  CHECK(t.draw("0c 01 0a 04 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 7);
  CHECK(t.draw("0c 03 0a 02 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 7);
  CHECK(t.draw("0c 05 0a 02 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 7);
  CHECK(t.draw("0c 02 0a 02 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 2);
  // The color 8 is the background.
  CHECK(t.draw("26 02 ff 08 " + line) == CommandResult::Done);
  CHECK_EQ(t.count(), 0);
  CHECK(t.draw("26 02 00 05 " + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 5);
}

TEST(graphics_areas) {
  GraphicsTester t;
  // A square with 10 pixels in each direction, without its boundary.
  const std::string square = "c1 14 0000 0000 000a 0000 000a 000a 0000 000a 0000 0000 ";
  CHECK(t.draw("0a 01 68 80 " + square + "60 02 00 00") == CommandResult::Done);
  CHECK_EQ(t.count(), 100);
  // The boundary has one pixel more. With the exclusive mix, no pixel
  // changes two times.
  t.terminal.active_screen().erase_graphics();
  CHECK(t.draw("0c 04 68 c0 " + square + "60 02 00 00") == CommandResult::Done);
  CHECK_EQ(t.count(), 121);
  // A square in a square is a hole.
  t.terminal.active_screen().erase_graphics();
  CHECK(t.draw("68 80 " + square + "c1 14 0002 0002 0008 0002 0008 0008 0002 0008 0002 0002 60 02 00 00") ==
        CommandResult::Done);
  CHECK_EQ(t.count(), 64);
  // The pattern X'0F' is empty. X'0A' has horizontal lines.
  t.terminal.active_screen().erase_graphics();
  CHECK(t.draw("28 0f 68 80 " + square + "60 02 00 00") == CommandResult::Done);
  CHECK_EQ(t.count(), 0);
  CHECK(t.draw("28 0a 68 80 " + square + "60 02 00 00") == CommandResult::Done);
  CHECK(t.count() == 20 || t.count() == 30);
}

TEST(graphics_arcs) {
  GraphicsTester t;
  // A circle with the radius 20: the arc parameters are 1, and the
  // multiplier is 20.
  CHECK(t.draw("22 08 0001 0001 0000 0000 c7 06 0000 0000 14 00") == CommandResult::Done);
  for (const auto& [x, y] : {std::pair{20, 0}, {-20, 0}, {0, 20}, {0, -20}}) {
    CHECK_EQ(t.color(x, y), 4);
  }
  CHECK_EQ(t.color(0, 0), 0);
  // A fillet with two points is a line. With more points it is a curve that
  // does not go through the corner.
  CHECK(t.draw("c5 08 0064 0000 006e 0000") == CommandResult::Done);
  CHECK_EQ(t.color(105, 0), 4);
  CHECK(t.draw("c5 0c 0064 0032 008c 0032 008c 005a") == CommandResult::Done);
  CHECK_EQ(t.color(100, 50), 4);
  CHECK_EQ(t.color(140, 90), 4);
  CHECK_EQ(t.color(140, 50), 0);
  CHECK_EQ(t.color(130, 60), 4);
}

TEST(graphics_image) {
  // The example for the order Image Data in SC33-0332: a frame of 9 by 4.
  GraphicsTester t;
  CHECK(t.draw("21 04 fe98 00c0 91 06 0000 0009 0004 92 02 ff80 92 02 8080 92 02 8080 92 02 ff80 93 02 0000") ==
        CommandResult::Done);
  const auto cell = t.cell(0);
  CHECK(cell[0] == "444444444");
  CHECK(cell[1] == "4.......4");
  CHECK(cell[3] == "444444444");
  CHECK(cell[4] == ".........");
  // An image without a width is empty.
  const int before = t.count();
  CHECK(t.draw("91 06 0000 0000 0004 92 02 ff80 93 02 0000") == CommandResult::Done);
  CHECK_EQ(t.count(), before);
}

TEST(graphics_text) {
  GraphicsTester t;
  // The same string at a position, and at the current position.
  CHECK(t.draw("c3 06 fe98 0000 c1c2") == CommandResult::Done);
  const auto first = t.cell(11 * 80);
  CHECK(t.cell(11 * 80 + 1) != first);
  CHECK(t.cell(11 * 80 + 2) == std::vector<std::string>(16, "........."));
  CHECK(t.draw("21 04 0000 0000 83 01 c1") == CommandResult::Done);
  CHECK(t.cell(11 * 80 + 40) == first);
  // A larger cell, and a character at each place. The characters get the
  // new size only with the stroke precision.
  CHECK(t.draw("39 02 33 04 0012 0020 c3 06 0000 0020 c1c1") == CommandResult::Done);
  CHECK(t.cell(9 * 80 + 40) == first);
  CHECK(t.cell(9 * 80 + 42) == first);
  // From top to bottom, the position is the upper left corner.
  CHECK(t.draw("3a 02 c3 06 fe98 00c0 c1c1") == CommandResult::Done);
  CHECK(t.cell(0) == first);
  CHECK(t.cell(80) == first);
  // A symbol of the host.
  CHECK(t.host("f3 00 0c 06 83 45 41 08 04 00 08 01 ff") == CommandResult::Done);
  CHECK(t.draw("38 45 0a 02 c3 05 0000 0000 41") == CommandResult::Done);
  CHECK(t.cell(11 * 80 + 40)[0] == "22222222.");
}

TEST(graphics_markers) {
  GraphicsTester t;
  CHECK(t.draw("29 02 c2 08 0000 0000 0014 0000") == CommandResult::Done);
  CHECK_EQ(t.count(), 2 * 17);
  CHECK_EQ(t.color(20, 4), 4);
  // X'82' draws also at the current position. X'09' is a dot.
  CHECK(t.draw("29 09 21 04 0000 0064 82 04 000a 0064") == CommandResult::Done);
  CHECK_EQ(t.color(0, 100), 4);
  CHECK_EQ(t.color(10, 100), 4);
  // The marker cell changes the size with the stroke precision.
  CHECK(t.draw("3b 03 29 02 37 04 0012 0012 c2 04 0064 0000") == CommandResult::Done);
  CHECK_EQ(t.color(108, 0), 4);
}

TEST(graphics_segments) {
  GraphicsTester t;
  const Bytes all = segment("0a 02 c1 08 0000 0000 0009 0000");
  // The host can divide a segment into fields that belong together.
  Bytes first(all.begin(), all.begin() + 20), last = bytes("0f 10 00 40 00");
  first[3] = 0x80;
  last.insert(last.end(), all.begin() + 20, all.end());
  CHECK(t.terminal.receive(structured({first, last})) == CommandResult::Done);
  CHECK_EQ(t.count(), 10);
  // Append keeps the attributes and the position.
  Bytes more = segment("81 04 0009 0009");
  more[12] = 0x06;
  CHECK(t.terminal.receive(structured({more})) == CommandResult::Done);
  CHECK_EQ(t.color(9, 9), 2);
  // An invisible segment does not draw.
  Bytes hidden = segment("c1 08 0000 0050 0009 0050");
  hidden[11] = 0x80;
  CHECK(t.terminal.receive(structured({hidden})) == CommandResult::Done);
  CHECK_EQ(t.color(0, 80), 0);
  // Errors: an order that is not complete, an image, and a stored picture.
  CHECK(t.draw("c1 08 0000") == CommandResult::BadCommand);
  CHECK(t.host("f3 00 08 0f 10 00 c0 01 70") == CommandResult::BadCommand);
  Bytes stored = all;
  stored[3] = 0xe0;
  CHECK(t.terminal.receive(structured({stored})) == CommandResult::BadCommand);
}

TEST(graphics_erase) {
  GraphicsTester t;
  const std::string line = "c1 08 0000 0000 0009 0000 ";
  CHECK(t.draw(line) == CommandResult::Done);
  // Erase/Write keeps the picture without the reset bit.
  CHECK(t.host("f5 83") == CommandResult::Done);
  CHECK_EQ(t.count(), 10);
  CHECK(t.host("f5 c3") == CommandResult::Done);
  CHECK_EQ(t.count(), 0);
  // The instruction, Erase/Reset and the Clear key.
  CHECK(t.draw(line) == CommandResult::Done);
  CHECK(t.control("0a 00") == CommandResult::Done);
  CHECK_EQ(t.count(), 0);
  CHECK(t.draw(line) == CommandResult::Done);
  CHECK(t.host("f3 00 04 03 00") == CommandResult::Done);
  CHECK_EQ(t.count(), 0);
  CHECK(t.draw(line) == CommandResult::Done);
  CHECK(t.host("f1 c3") == CommandResult::Done);
  CHECK_EQ(t.press(Key::Clear), bytes("6d"));
  CHECK_EQ(t.count(), 0);
}

TEST(graphics_defaults) {
  GraphicsTester t;
  const std::string line = "c1 08 0000 0000 0009 0000 ";
  // The color and the mix. Then only the color again, with the usual value.
  CHECK(t.control("21 07 00 a000 8f ff02 04") == CommandResult::Done);
  CHECK(t.draw(line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 2);
  CHECK(t.draw(line + "0a 01 0a 00 " + line + line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 0);
  CHECK(t.control("21 04 00 8000 00") == CommandResult::Done);
  CHECK(t.draw(line) == CommandResult::Done);
  CHECK_EQ(t.color(5, 0), 4);
  CHECK(t.control("21 03 00 8000") == CommandResult::BadCommand);
}

TEST(graphics_cursor) {
  GraphicsTester t;
  CHECK(t.cells()[11 * 80 + 40].picture == 0);
  CHECK(t.control("31 06 c0 0f 0000 0000 08 00") == CommandResult::Done);
  const auto shown = t.cells()[11 * 80 + 40].picture;
  CHECK(shown != 0);
  CHECK(t.cell(11 * 80 + 40)[15] == "77777777.");
  CHECK_EQ(t.count(), 0);
  // Move only x.
  CHECK(t.control("31 04 80 0f 0001") == CommandResult::Done);
  CHECK(t.cells()[11 * 80 + 40].picture != shown);
  CHECK(t.control("09 00") == CommandResult::Done);
  CHECK(t.cells()[11 * 80 + 40].picture == 0);
}

TEST(graphics_behind_text) {
  GraphicsTester t;
  CHECK(t.host("f5 c3 " + at(11 * 80 + 40) + "c1 28 46 ff c1") == CommandResult::Done);
  CHECK(t.draw("c1 08 0000 0000 0020 0000") == CommandResult::Done);
  const auto cells = t.cells();
  CHECK(cells[11 * 80 + 40].picture != 0);
  CHECK(cells[11 * 80 + 40].character == U'A');
  // X'FF' hides the picture behind a character.
  CHECK(cells[11 * 80 + 41].picture == 0);
  CHECK(cells[11 * 80 + 42].picture != 0);
}

TEST(graphics_off) {
  GraphicsTester t({.graphics = false});
  CHECK(t.draw("c1 08 0000 0000 0020 0000") == CommandResult::BadCommand);
  CHECK(t.host("f3 00 07 06 01 41 41 02") == CommandResult::BadCommand);
}

TEST(graphics_on_paper) {
  GraphicsTester t;
  // Two cells of a line in red, and a reversed symbol after them.
  CHECK(t.host("f3 00 0c 06 83 41 41 02 04 00 08 01 ff") == CommandResult::Done);
  CHECK(t.host("f5 c3 " + at(11 * 80 + 42) + "28 43 41 28 41 f2 41") == CommandResult::Done);
  CHECK(t.draw("0a 02 c1 08 0000 0000 0011 0000") == CommandResult::Done);
  PageSetup setup;
  setup.color = true;
  setup.skip_empty = true;
  const auto palette = Appearance::default_colors();
  const PrintScreen screen(t.terminal.active_screen(), palette);
  const auto pages = print_screens({&screen, 1}, setup, {});
  CHECK_EQ(pages.size(), 1u);
  CHECK_EQ(pages[0].pictures.size(), 1u);
  const PrintPicture& picture = pages[0].pictures[0];
  CHECK_EQ(picture.columns, 27);
  CHECK_EQ(picture.rows, 16);
  const auto pixel = [&](int x, int y) { return picture.pixels[static_cast<std::size_t>(y) * 27 + x]; };
  const auto red = palette[static_cast<std::size_t>(Color::Red)];
  CHECK_EQ(pixel(0, 15), red);
  CHECK_EQ(pixel(0, 14), 0xffffffu);
  CHECK_EQ(pixel(18, 0), 0xffffffu);
  CHECK(pixel(18, 1) != 0xffffffu);
  // Without colors, the line is black.
  setup.color = false;
  const auto black = print_screens({&screen, 1}, setup, {});
  CHECK_EQ(black[0].pictures[0].pixels[15 * 27], 0u);
}

// ---------------------------------------------------------------------------
// Approved pictures

TEST(graphics_picture_shapes) {
  GraphicsTester t;
  std::string orders;
  // All line types.
  for (int type = 1; type <= 8; ++type) {
    orders += "18 " + test::hex(type, 1) + " 0a " + test::hex((type - 1) % 7 + 1, 1) + " c1 08 " +
              test::hex(-350, 2) + test::hex(186 - 8 * type, 2) + test::hex(-200, 2) + test::hex(186 - 8 * type, 2);
  }
  orders += "18 07 19 02 0a 07 c1 08 fea2 0070 ff38 0078 19 01 ";
  // All patterns, in squares with a boundary.
  for (int pattern = 1; pattern <= 16; ++pattern) {
    const int x = -350 + (pattern - 1) % 8 * 44, y = 50 - (pattern - 1) / 8 * 44;
    orders += "28 " + test::hex(pattern, 1) + " 0a " + test::hex(pattern % 7 + 1, 1) + " 68 c0 c1 14 ";
    for (const auto& [dx, dy] : {std::pair{0, 0}, {40, 0}, {40, 40}, {0, 40}, {0, 0}}) {
      orders += test::hex(x + dx, 2) + test::hex(y + dy, 2);
    }
    orders += "60 02 0000 ";
  }
  // All markers.
  for (int marker = 1; marker <= 10; ++marker) {
    orders += "29 " + test::hex(marker, 1) + " 0a " + test::hex(marker % 7 + 1, 1) + " c2 04 " +
              test::hex(-340 + 20 * marker, 2) + test::hex(-20, 2);
  }
  // Circles, an ellipse at an angle, and a curve.
  orders += "0a 06 22 08 0001 0001 0000 0000 c7 06 0096 0082 28 00 c7 06 0096 0082 1e 80 "
            "0a 05 22 08 0050 0014 fff6 0028 c7 06 0096 0082 01 00 "
            "0a 03 c5 18 0032 0000 005a 0050 0082 ffb0 00aa 0050 00d2 ffb0 00fa 0000 ";
  CHECK(t.draw(orders) == CommandResult::Done);
  CHECK(t.matches("shapes"));
}

TEST(graphics_picture_text) {
  GraphicsTester t;
  // All characters of the code page 37, in the usual size.
  std::string orders = "0a 04 ";
  for (int row = 4; row < 16; ++row) {
    orders += "c3 14 " + test::hex(-350, 2) + test::hex(170 - 16 * (row - 4), 2);
    for (int column = 0; column < 16; ++column) {
      orders += test::hex(std::min(row * 16 + column, 0xfe), 1);
    }
  }
  // Large text, text at an angle, leaning text, and the four directions.
  orders += "39 03 33 04 0024 0040 0a 02 c3 08 ff38 0064 c7998197 "
            "33 04 0012 0020 0a 05 34 04 0001 0001 c3 08 0064 ff9c c1958793 34 04 0001 0000 "
            "0a 06 35 04 0001 0002 c3 08 ff38 001e e2888581 35 04 0000 0001 0a 07 ";
  for (int direction = 1; direction <= 4; ++direction) {
    orders += "3a " + test::hex(direction, 1) + " c3 07 00c8 0000 f1f2f3 ";
  }
  CHECK(t.draw(orders) == CommandResult::Done);
  CHECK(t.matches("text"));
}

TEST(graphics_random_data_is_safe) {
  GraphicsTester t;
  std::uint32_t seed = 1;
  const auto random = [&] { return static_cast<std::uint8_t>((seed = seed * 1664525 + 1013904223) >> 24); };
  constexpr std::uint8_t kCodes[] = {0x08, 0x0a, 0x0c, 0x18, 0x19, 0x21, 0x22, 0x26, 0x28, 0x29, 0x33, 0x34, 0x35,
                                     0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x60, 0x68, 0x81, 0x82, 0x83, 0x85, 0x87,
                                     0x91, 0x92, 0x93, 0xa1, 0xc1, 0xc2, 0xc3, 0xc5, 0xc7, 0xd1, 0xe1};
  for (int i = 0; i < 300; ++i) {
    Bytes field = segment("");
    const std::size_t start = field.size();
    for (int order = 0; order < 20; ++order) {
      const std::uint8_t code = kCodes[random() % std::size(kCodes)];
      field.push_back(code);
      const int length = (code & 0x88) == 8 ? 1 : random() % 24;
      if ((code & 0x88) != 8) {
        field.push_back(static_cast<std::uint8_t>(length));
      }
      for (int byte = 0; byte < length; ++byte) {
        field.push_back(random());
      }
    }
    field[13] = static_cast<std::uint8_t>((field.size() - start) >> 8);
    field[14] = static_cast<std::uint8_t>(field.size() - start);
    t.terminal.receive(structured({field}));
    Bytes symbols{0x06};
    for (int byte = 0; byte < 40; ++byte) {
      symbols.push_back(random());
    }
    symbols[4] = static_cast<std::uint8_t>(symbols[4] % 12);
    t.terminal.receive(structured({symbols}));
    t.cells();
  }
}
