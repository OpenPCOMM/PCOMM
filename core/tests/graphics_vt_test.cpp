// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the graphics of a VT340: sixel and ReGIS.
#include <chrono>
#include <string>

#include "openpcomm/screen_vt.h"
#include "picture_file.h"
#include "test.h"

using namespace openpcomm;

namespace {

using Clock = std::chrono::steady_clock;

/// The time for a drawing that needs much work. It is long enough for a slow
/// computer with memory checks, and too short for a drawing without a limit.
constexpr std::chrono::seconds kTimeLimit{20};

/// A terminal that has text from the host.
struct Vt : ScreenVt {
  explicit Vt(const std::string& text, const char* machine = "VT340") : ScreenVt(options(machine)) { send(text); }
  void send(const std::string& text) { write(Bytes(text.begin(), text.end())); }

 private:
  static Options options(const char* machine) {
    Options out;
    out.machine = machine;
    return out;
  }
};

/// Return the cells of a screen.
std::vector<DisplayCell> cells_of(const ScreenVt& screen) {
  std::vector<DisplayCell> out(static_cast<std::size_t>(screen.size()));
  screen.render(out);
  return out;
}

/// Compare the graphics of a screen with an approved picture.
bool matches(const ScreenVt& screen, const std::string& name) {
  std::vector<CellPicture> pictures;
  const auto cells = cells_of(screen);
  for (int position = 0; position < screen.size(); ++position) {
    pictures.push_back(cells[position].picture != 0 ? screen.picture(position) : CellPicture(10, 20));
  }
  return test::matches_picture(
      {screen.rows() * 20, screen.columns() * 10},
      [&](int x, int y) {
        const Color color = pictures[y / 20 * screen.columns() + x / 10].at(x % 10, y % 20);
        return color == kPaper ? 0 : static_cast<std::uint32_t>(color) & 0xffffff;
      },
      name);
}

}  // namespace

TEST(vt_sixel) {
  // 10 columns of red in the first 6 rows, and 10 columns of green in the
  // next ones. Only the cell at the top left has pixels.
  const Vt screen("\x1bPq#1;2;100;0;0#1!10~-#2;2;0;100;0#2!10~\x1b\\");
  const auto cells = cells_of(screen);
  CHECK(cells[0].picture != 0);
  CHECK(cells[1].picture == 0);
  const CellPicture picture = screen.picture(0);
  CHECK_EQ(picture.columns, 10);
  CHECK_EQ(picture.rows, 20);
  CHECK(picture.at(0, 0) == rgb_color(0xff0000));
  CHECK(picture.at(9, 5) == rgb_color(0xff0000));
  CHECK(picture.at(9, 6) == rgb_color(0x00ff00));
  CHECK(picture.at(0, 12) == kPaper || picture.at(0, 12) == Color::Neutral);
}

TEST(vt_sixel_moves_with_the_text) {
  Vt screen("\x1bPq#1;2;100;0;0#1!10~\x1b\\");
  const auto picture = screen.picture(0).pixels;
  screen.send(std::string(24, '\n'));
  CHECK(cells_of(screen)[0].picture == 0);
  screen.scroll(screen.history());
  CHECK(cells_of(screen)[0].picture != 0);
  CHECK(screen.picture(0).pixels == picture);
  // Erase the screen.
  screen.send("\x1b[H\x1b[2J\x1b[3J");
  CHECK(cells_of(screen)[0].picture == 0);
}

TEST(vt_regis) {
  // A white line from the top left to the right, and a red box.
  const Vt screen("\x1bP0pS(E)W(I(W))P[0,0]V[99,0]W(I(R))P[200,100]V[+50][,+50][-50][,-50]\x1b\\");
  const auto cells = cells_of(screen);
  CHECK(cells[0].picture != 0);
  CHECK(cells[9].picture != 0);
  const CellPicture first = screen.picture(0);
  CHECK(first.at(5, 0) != kPaper && first.at(5, 0) != Color::Neutral);
  CHECK(first.at(5, 5) == kPaper || first.at(5, 5) == Color::Neutral);
  const int corner = 100 / 20 * 80 + 200 / 10;
  CHECK(screen.picture(corner).at(0, 5) != screen.picture(corner).at(5, 5));
}

TEST(vt_graphics_only_with_a_graphics_terminal) {
  const Vt screen("\x1bPq#1;2;100;0;0#1!10~\x1b\\", "VT220");
  CHECK(cells_of(screen)[0].picture == 0);
}

TEST(vt_regis_far_lines) {
  // Each line has almost all of its length off the picture.
  std::string text = "\x1bP0pS(E)W(I(W))P[-999999999,100]";
  for (int line = 0; line < 200; ++line) text += "V[999999999,100][-999999999,100]";
  const Clock::time_point start = Clock::now();
  const Vt screen(text + "\x1b\\");
  CHECK(Clock::now() - start < kTimeLimit);
  // The part in the picture is there.
  const int row = 100 / 20 * screen.columns();
  CHECK(cells_of(screen)[row].picture != 0);
  CHECK(cells_of(screen)[row + screen.columns() - 1].picture != 0);
}

TEST(vt_regis_macrographs_that_multiply) {
  // @B runs @A 16 times, @C runs @B 16 times, and so on.
  std::string text = "\x1bP0pS(E)@:AV[+1]@;";
  for (char name = 'B'; name <= 'I'; ++name) {
    text += std::string("@:") + name;
    for (int call = 0; call < 16; ++call) text += std::string("@") + static_cast<char>(name - 1);
    text += "@;";
  }
  const Clock::time_point start = Clock::now();
  Vt screen(text + "@I\x1b\\");
  CHECK(Clock::now() - start < kTimeLimit);
  // The terminal still operates.
  screen.send("\x1b[HOK");
  CHECK(cells_of(screen)[0].character == U'O');
}

TEST(vt_pictures_have_a_memory_limit) {
  // Without sixel scrolling, each picture starts at the top of the screen and
  // replaces the last one. The line feed moves one row of it to the old rows,
  // and this row keeps the full picture of 12 MB. The limit is 128 MB.
  constexpr int kPictures = 30;
  Vt screen("\x1b[?80h");
  for (int picture = 0; picture < kPictures; ++picture) {
    screen.send("\x1bPq\"1;1;2048;2048~\x1b\\\x1b[24;1H\n");
  }
  CHECK_EQ(screen.history(), kPictures);
  // Only the newest pictures stay.
  int kept = 0;
  bool newest_first = true;
  for (int row = 0; row < kPictures; ++row) {
    screen.scroll_to_end();
    screen.scroll(row + 1);
    const bool has_picture = cells_of(screen)[0].picture != 0;
    if (has_picture && kept != row) newest_first = false;
    kept += has_picture;
  }
  CHECK(newest_first);
  CHECK_EQ(kept, 10);
}

TEST(vt_picture_sixel) {
  std::string text = "\x1bPq\"1;1;320;96";
  // 16 colors as bars, then a pattern in each color.
  for (int color = 0; color < 16; ++color) {
    text += "#" + std::to_string(color) + "!20~";
  }
  text += "$-";
  for (int line = 0; line < 8; ++line) {
    for (int color = 0; color < 16; ++color) {
      text += "#" + std::to_string((color + line) % 16) + "!10" + static_cast<char>('?' + (1 << line % 6)) + "!10~";
    }
    text += "-";
  }
  CHECK(matches(Vt(text + "\x1b\\"), "sixel"));
}

TEST(vt_picture_regis) {
  const std::string text =
      "\x1bP0pS(E)"
      // Lines with patterns, and the colors.
      "W(I1)P[20,20]V[+200]W(P2I2)P[20,30]V[+200]W(P3I3)P[20,40]V[+200]W(P4I4)P[20,50]V[+200]W(P1)"
      // Circles and an arc.
      "W(I5)P[400,120]C[+80]W(I6)C[+40]W(I7)P[600,120]C(A90)[+60]"
      // A curve through points.
      "W(I3)P[20,300]C(B)[+60,-60][+60,+120][+60,-120][+60,+60](E)"
      // A filled polygon and a shaded area.
      "W(I2)P[400,300]F(V[+80][,+80][-80][,-80])W(I4,S1)P[520,340]V[+100,-60]W(S0)"
      // Text in two sizes and at an angle.
      "W(I7)P[20,400]T'ReGIS 340'P[300,420]T(S3)'Big'P[640,420]T(S1D45)'Angle'"
      "\x1b\\";
  CHECK(matches(Vt(text), "regis"));
}
