// SPDX-License-Identifier: AGPL-3.0-only
// Measures the work for one screen update. The loads are made in this file.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "measure.h"
#include "openpcomm/hotspot.h"
#include "openpcomm/pdf_output.h"
#include "openpcomm/printer3270.h"
#include "openpcomm/ind_file.h"
#include "openpcomm/printer_definition.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"
#include "openpcomm/screen_vt.h"
#include "openpcomm/translation.h"

using namespace openpcomm;

namespace {

/// Make an Erase/Write Alternate that fills the screen.
/// @param size          The number of positions.
/// @param field_length  The number of positions of each field, with its attribute.
Bytes full_screen(int size, int field_length) {
  Bytes out{0x7e, 0xc3, 0x11, 0x40, 0x40};
  for (int position = 0; position < size; ++position) {
    const int column = position % field_length;
    if (column == 0) {
      const auto attribute = static_cast<std::uint8_t>(position / field_length % 2 == 0 ? 0x60 : 0xc1);
      out.insert(out.end(), {0x29, 2, 0xc0, attribute, 0x42, 0xf5});
    } else {
      out.push_back(static_cast<std::uint8_t>(0xc1 + position % 9));
    }
  }
  return out;
}

/// Measure the parts of a screen update for one size.
void measure_screen(const char* name, ScreenSize size, int field_length) {
  std::printf("%s, a field has %d positions\n", name, field_length);
  Terminal3270 terminal({.alternate = size});
  const Bytes write = full_screen(size.rows * size.columns, field_length);
  measure("  write all cells", [&] { terminal.receive(write); });
  ScreenImage image;
  image.update(terminal);
  measure("  find the changed cells", [&] { image.update(terminal); });
  const HotspotSettings settings;
  const HotspotFinder finder(settings, KeyboardType::Keyboard3270, {});
  measure("  find the hotspots", [&] { finder.find_all(terminal.active_screen()); });
  measure("  make the reply of Enter", [&] { terminal.active_screen().read_modified(); });
  measure("  Tab", [&] { terminal.active_screen().tab(); });
  measure("  Back Tab", [&] { terminal.active_screen().back_tab(); });
  terminal.active_screen().set_cursor(terminal.size() / 2 + 1);
  measure("  type one character", [&] {
    terminal.active_screen().set_cursor(terminal.size() / 2 + 1);
    terminal.active_screen().type(0xc1, true);
  });
}

/// Make an Object Picture field with one segment.
/// @param count  The number of shapes.
/// @param add    Adds the orders of one shape, from its number.
template <typename Add>
Bytes graphics_field(int count, Add add) {
  Bytes orders;
  for (int i = 0; i < count; ++i) {
    add(orders, i);
  }
  Bytes out{0xf3};
  append16(out, static_cast<int>(orders.size()) + 21);
  append(out, Bytes{0x0f, 0x10, 0x00, 0xc0, 0x00, 0x70, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00});
  append16(out, static_cast<int>(orders.size()));
  append(out, Bytes(4));
  append(out, orders);
  return out;
}

/// Measure the vector graphics of a 3270 host.
void measure_graphics() {
  std::printf("3270 vector graphics, 720 x 384 pixels\n");
  Terminal3270 terminal{{}};
  const auto point = [](Bytes& out, int number) {
    append16(out, number * 137 % 700 - 350);
    append16(out, number * 91 % 380 - 190);
  };
  const Bytes lines = graphics_field(1000, [&](Bytes& out, int i) {
    append(out, Bytes{0x0a, static_cast<std::uint8_t>(1 + i % 7), 0xc1, 8});
    point(out, i);
    point(out, 3 * i + 1);
  });
  const Bytes areas = graphics_field(100, [&](Bytes& out, int i) {
    append(out, Bytes{0x28, static_cast<std::uint8_t>(1 + i % 16), 0x68, 0xc0, 0xc1, 16});
    for (int corner = 0; corner < 4; ++corner) {
      point(out, i + corner);
    }
    append(out, Bytes{0x60, 2, 0, 0});
  });
  measure("  1000 lines", [&] { terminal.receive(lines); });
  measure("  100 areas with patterns", [&] { terminal.receive(areas); });
  measure("  the pictures of all cells", [&] { terminal.pictures(0, terminal.size()); });
}

/// Measure a translation of the program.
void measure_translation() {
  std::ifstream in(OPENPCOMM_TRANSLATIONS "/de.po", std::ios::binary);
  const std::string po(std::istreambuf_iterator<char>(in), {});
  std::printf("German, %zu texts\n", Translation(po).texts().size());
  measure("  read the file", [&] { Translation language(po); });
  const Translation language(po);
  measure("  a text of the program", [&] { language.find("Cancel"); });
  measure("  a message with a value", [&] { language.message("The program cannot read the file a.ws."); });
  measure("  an unknown message with four sentences", [&] { language.message("One 1. Two 2. Three 3. Four 4."); });
}

/// Make a Write to Display that clears and fills the screen.
/// @param size         The size of the screen.
/// @param field_count  The number of input fields in each row.
Bytes full_screen_5250(ScreenSize size, int field_count) {
  // Clear Unit, or Clear Unit Alternate for the large screen.
  Bytes out = size.columns == 80 ? Bytes{0x04, 0x40} : Bytes{0x04, 0x20, 0x00};
  out.insert(out.end(), {0x04, 0x11, 0x00, 0x08, 0x01, 0x07, 0, 0, 0, 0, 0, 0, 0});
  const int width = size.columns / field_count;
  for (int row = 1; row <= size.rows; ++row) {
    for (int i = 0; i < field_count; ++i) {
      // Half of the positions are text. The other half is an input field.
      const auto column = static_cast<std::uint8_t>(i * width + 1);
      out.insert(out.end(), {0x11, static_cast<std::uint8_t>(row), column, 0x22});
      for (int j = 1; j < width / 2; ++j) {
        out.push_back(static_cast<std::uint8_t>(0xc1 + j % 9));
      }
      out.insert(out.end(), {0x1d, 0x48, 0x00, 0x24, 0x00, static_cast<std::uint8_t>(width / 2 - 2)});
      for (int j = 2; j < width / 2; ++j) {
        out.push_back(0xf1);
      }
    }
  }
  out.insert(out.end(), {0x04, 0x52, 0x00, 0x08});
  return out;
}

/// Measure the parts of a 5250 screen update for one size.
void measure_screen_5250(const char* name, const char* model, ScreenSize size, int field_count) {
  std::printf("5250 %s, a row has %d input fields\n", name, field_count);
  Terminal5250 terminal({.model = *Model5250::find(model)});
  terminal.reset();
  const Record5250 write{Opcode5250::PutGet, 0, full_screen_5250(size, field_count)};
  measure("  write all cells", [&] { terminal.receive(write); });
  std::vector<DisplayCell> cells(static_cast<std::size_t>(terminal.screen().size()));
  measure("  make the picture", [&] { terminal.screen().render(cells); });
  measure("  make the reply of Enter", [&] { terminal.screen().read_fields(ReadFormat5250::Modified); });
  measure("  Tab", [&] { terminal.key(Key::Tab); });
  measure("  Back Tab", [&] { terminal.key(Key::BackTab); });
  terminal.key(Key::Home);
  measure("  type one character", [&] {
    terminal.type(U'1');
    terminal.key(Key::Left);
  });
}

/// Measure the work for the output of a VT host.
/// @param name  The name of the load.
/// @param text  Approximately 64 KB from the host.
void measure_screen_vt(const char* name, const std::string& text) {
  std::printf("VT 24x80, %zu KB of %s\n", text.size() / 1024, name);
  ScreenVt screen({.history = 1000});
  const Bytes data(text.begin(), text.end());
  measure("  use the text", [&] { screen.write(data); });
  std::vector<DisplayCell> cells(static_cast<std::size_t>(screen.size()));
  measure("  make the picture", [&] { screen.render(cells); });
  ScreenImage image;
  image.update(screen);
  measure("  find the changed cells", [&] { image.update(screen); });
}

/// Repeat a text until it has 64 KB.
/// @param make  Makes the text for a number.
template <typename Make>
std::string repeat(Make make) {
  std::string out;
  for (int i = 0; out.size() < 64 * 1024; ++i) {
    out += make(i);
  }
  return out;
}

/// Measure a print job of a host with 1000 lines of 120 characters.
void measure_print_job() {
  std::puts("Host printer, 1000 lines with 120 characters");
  const Bytes line = [] {
    Bytes out{0x28, 0x41, 0xf8, 0xc1, 0xc2, 0x28, 0x41, 0x00};  // Two bold characters.
    for (int i = 2; i < 120; ++i) {
      out.push_back(static_cast<std::uint8_t>(i % 9 == 0 ? 0x40 : 0xc1 + i % 9));
    }
    out.push_back(0x15);
    return out;
  }();
  Printer3270 printer({});
  const auto job = [&] {
    for (int i = 0; i < 1000; ++i) {
      printer.receive_scs(line);
    }
    printer.end_job(true);
    return *printer.take_job();
  };
  measure("  make the pages", [&] { job(); });
  Printer5250 printer5250({});
  measure("  the same data for a 5250 printer", [&] {
    for (int i = 0; i < 1000; ++i) {
      printer5250.receive(line);
    }
    printer5250.end_job();
    printer5250.take_job();
  });
  const HostJob pages = job();
  measure("  fit the pages on the paper", [&] { fit_pages(pages.pages, {}, {}); });
  measure("  write the PDF file", [&] { PdfOutput(Bytes()).write({"", pages.pages}); });
  const PrinterDefinition printer_file("FORWARD_HORIZONTAL_SKIP=1B 5C word-value(LH)\nHORIZONTAL_PEL=180\n");
  measure("  write the codes of a printer definition", [&] { DefinitionOutput(printer_file).write({"", pages.pages}); });
  measure("  write the text file", [&] { TextOutput().write({"", pages.pages}); });
}

/// Measure the changes to the data of a file transfer, for 1 MB.
void measure_transfer() {
  std::puts("File transfer, 1 MB");
  constexpr int kSize = 1 << 20;
  Bytes text, binary;
  for (int i = 0; i < kSize; ++i) {
    text.push_back(static_cast<std::uint8_t>(i % 60 == 59 ? '\n' : 'A' + i % 53));
    binary.push_back(static_cast<std::uint8_t>(i * 7 + i / 256));
  }
  measure("  text for the host", [&] { TransferText({}).to_host(text, true); });
  measure("  text from the host", [&] { TransferText({}).to_local(text); });
  Bytes codes;
  measure("  data for the screen method", [&] {
    codes.clear();
    CutCode code;
    for (const std::uint8_t byte : binary) {
      code.encode(codes, byte);
    }
  });
  measure("  data from the screen method", [&] { CutCode().decode(codes); });
}

}  // namespace

int main() {
  measure_translation();
  measure_graphics();
  measure_transfer();
  measure_print_job();
  measure_screen_vt("lines", repeat([](int i) { return "The line " + std::to_string(i) + " of a log file, with some words in it.\r\n"; }));
  measure_screen_vt("colors and positions", repeat([](int i) {
    return "\x1b[" + std::to_string(i % 24 + 1) + ";" + std::to_string(i % 70 + 1) + "H\x1b[1;3" +
           std::to_string(i % 8) + "mword\x1b[0m";
  }));
  measure_screen_vt("UTF-8 lines", repeat([](int) { return std::string("Größe: 5 µm, Preis: 12 €, Ελληνικά, 日本語\r\n"); }));
  measure_screen("27x132", {27, 132}, 12);
  measure_screen("127x129", {127, 129}, 12);
  measure_screen("127x129", {127, 129}, 2);
  measure_screen("127x129", {127, 129}, 127 * 129);
  measure_screen_5250("24x80", "3179-2", {24, 80}, 1);
  measure_screen_5250("27x132", "3477-FC", {27, 132}, 1);
  measure_screen_5250("27x132", "3477-FC", {27, 132}, 9);
}
