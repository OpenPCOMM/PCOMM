// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the menus and dialogs.
#include "dialog.h"

#include "fake_console.h"
#include "menu.h"
#include "test.h"

using namespace openpcomm::dos;

namespace {

/// Give a key to a layer.
void press(Layer& layer, std::uint16_t code, Modifiers modifiers = {}) {
  layer.handle(KeyPress::from_bios(code, modifiers));
}

/// Press and release the left button of the mouse.
void click(Layer& layer, int row, int column) {
  using openpcomm::MouseEvent;
  for (const auto action : {MouseEvent::Action::Press, MouseEvent::Action::Release}) {
    layer.handle(MouseInput{MouseEvent::Button::Left, action, false, row, column});
  }
}

}  // namespace

TEST(text_field_edits_its_value) {
  std::string value = "host";
  TextField field("Name", value, 10, false, 6);
  const auto key = [&field](std::uint16_t code) { field.handle(KeyPress::from_bios(code, {})); };
  key(0x4700);  // Home
  key('x');
  key(0x5300);  // Delete
  CHECK_EQ(value, "xost");
  key(0x4f00);  // End
  key(0x0e08);  // Backspace
  CHECK_EQ(value, "xos");
  for (int i = 0; i < 5; ++i) {
    key('1');
  }
  CHECK_EQ(value, "xos111");
}

TEST(password_does_not_show) {
  std::string value = "secret";
  test::FakeConsole console;
  TextField("Password", value, 10, true).draw(console.surface(), 0, 0, true);
  CHECK_EQ(console.row(0).substr(0, 10), "******    ");
}

TEST(dialog_checks_the_values) {
  std::string value;
  int done = 0;
  Dialog dialog("Test");
  dialog.add<TextField>("Value", value, 10)
      .button("&OK", [&done] { ++done; }, [&value] { return std::string(value.empty() ? "No value." : ""); })
      .button("&Cancel");
  test::FakeConsole console;
  dialog.draw(console.surface());
  press(dialog, 0x1c0d);
  CHECK(!dialog.done());
  dialog.draw(console.surface());
  CHECK(console.shows("No value."));
  press(dialog, 'a');
  press(dialog, 0x1c0d);
  CHECK(dialog.done());
  dialog.take_action()();
  CHECK_EQ(done, 1);
}

TEST(menu_with_keys_and_mouse) {
  int chosen = 0;
  const std::vector<Menu> menus = {
      {"&One", {{"&First", [&chosen] { chosen = 1; }, ""}, {}, {"&Second", [&chosen] { chosen = 2; }, ""}}},
      {"&Two", {{"&Third", [&chosen] { chosen = 3; }, ""}, {"&Off", [&chosen] { chosen = 4; }, "", false}}}};
  MenuBar down(menus, 0);
  press(down, 0x5000);  // Down goes over the separator.
  press(down, 0x1c0d);
  down.take_action()();
  CHECK_EQ(chosen, 2);

  MenuBar letter(menus, 0);
  press(letter, 0x1400, {.alt = true});  // Alt+T
  press(letter, 0x186f);                 // O is not available now.
  CHECK(!letter.done());
  press(letter, 0x1474);
  letter.take_action()();
  CHECK_EQ(chosen, 3);

  MenuBar mouse(menus, 1);
  click(mouse, 0, 3);
  click(mouse, 2, 5);
  mouse.take_action()();
  CHECK_EQ(chosen, 1);
}

TEST(list_moves_to_the_selected_line) {
  std::vector<std::string> lines;
  for (int i = 0; i < 40; ++i) {
    lines.push_back("line " + std::to_string(i));
  }
  int chosen = -1;
  ListWindow list("List", lines, [&chosen](int line) { chosen = line; });
  test::FakeConsole console;
  list.draw(console.surface());
  press(list, 0x4f00);  // End
  list.draw(console.surface());
  CHECK(console.shows("line 39"));
  press(list, 0x4800);  // Up
  press(list, 0x1c0d);
  list.take_action()();
  CHECK_EQ(chosen, 38);
}

TEST(text_wraps_at_spaces) {
  CHECK((wrap_text("one two three", 7) == std::vector<std::string>{"one two", "three"}));
  CHECK((wrap_text("abcdefgh", 5) == std::vector<std::string>{"abcde", "fgh"}));
}
