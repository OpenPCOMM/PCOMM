// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the keypad, the mouse, the hotspots and the response time.
#include "openpcomm/hotspot.h"
#include "openpcomm/keypad.h"
#include "openpcomm/mouse_map.h"
#include "openpcomm/response_time.h"
#include "openpcomm/screen_text.h"
#include "openpcomm/toolbar_layout.h"
#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;

namespace {

/// Return a screen that shows a text.
ScreenText screen_with(const std::string& text) {
  ScreenText out(24, 80);
  out.write(Bytes(text.begin(), text.end()));
  return out;
}

/// Return the hotspots of a text, for example 1+3:[pf3] for the columns 1 to 3.
std::string spots(const std::string& text, KeyboardType type = KeyboardType::Keyboard3270) {
  const std::vector<std::string> macros = {"Logon"};
  HotspotSettings settings;
  settings.macros = true;
  std::string out;
  for (const Hotspot& spot : HotspotFinder(settings, type, macros).find_all(screen_with(text))) {
    out += (out.empty() ? "" : " ") + std::to_string(spot.place.column) + "+" + std::to_string(spot.place.length) + ":" +
           (spot.url.empty() ? action_text(spot.action) : spot.url);
  }
  return out;
}

}  // namespace

TEST(keypad_files) {
  for (const auto type : {KeyboardType::Keyboard3270, KeyboardType::Keyboard5250, KeyboardType::KeyboardVt}) {
    Keypad keypad = Keypad::standard(type);
    for (const auto& pad : keypad.pads) {
      CHECK_EQ(pad.size(), 12u);
    }
    keypad.pads[1][2] = {"Sign on", RunMacro{"logon"}, 0xff8000};
    keypad.pads[1][3] = {"", TypeText{"a#\"b"}, {}};
    CHECK_EQ(Keypad::read(IniFile(keypad.to_file(type).text()), type) == keypad, true);
  }
  CHECK_EQ(Keypad::read(IniFile("[Profile]\r\nid=PMP\r\n"), KeyboardType::Keyboard3270).has_value(), false);
  CHECK_EQ(Keypad::read(IniFile("[OpenPCOMM]\nRows=99\nColumns=1\n"), KeyboardType::Keyboard3270).has_value(), false);
}

TEST(keypad_size_and_labels) {
  Keypad keypad = Keypad::standard(KeyboardType::Keyboard3270);
  keypad.resize(3, 4);
  CHECK_EQ(keypad.pads[0][0].text(), "PF1");
  CHECK_EQ(keypad.pads[0][3].text(), "");
  CHECK_EQ(keypad.pads[0][4].text(), "PF4");
  CHECK_EQ(keypad.pads[0].size(), 12u);
  CHECK_EQ((ActionButton{"", Key::Enter, {}}.text()), "Enter");
  CHECK_EQ((ActionButton{"", RunMacro{"logon"}, {}}.text()), "logon");
}

TEST(mouse_files) {
  MouseMap map;
  const MouseClick right{MouseEvent::Button::Right}, other{MouseEvent::Button::Left, true, false, true};
  CHECK_EQ(*map.find(right) == Action(Command::ShowKeypad), true);
  map.set(right, {});
  map.set(other, Key::Enter);
  CHECK_EQ(MouseMap::name(other), "Ctrl+Left double click");
  CHECK_EQ(MouseMap::read(IniFile(map.to_file(KeyboardType::Keyboard3270).text()), KeyboardType::Keyboard3270) == map, true);
  CHECK_EQ(map.find(right) == nullptr, true);
  CHECK_EQ(MouseMap::read(IniFile(""), KeyboardType::Keyboard3270).has_value(), false);
}

TEST(hotspots_of_keys) {
  CHECK_EQ(spots("PF3=End F12=Cancel fp7 PF24, (F1) 3=Exit"),
           "0+7:[pf3] 8+10:[pf12] 19+3:[pf7] 23+4:[pf24] 30+2:[pf1] 34+6:[pf3]");
  CHECK_EQ(spots("PF25 PF0 F F1X 3 12 FILE PF123 OFF3"), "");
  CHECK_EQ(spots("PF1 F5 F6 F20 F21", KeyboardType::KeyboardVt), "0+3:[vt pf1] 7+2:[vt f6] 10+3:[vt f20]");
}

TEST(hotspots_of_addresses_and_macros) {
  CHECK_EQ(spots("See https://example.com/a?b=1. or WWW.example.com, logon www. http://"),
           "4+25:https://example.com/a?b=1 34+15:http://WWW.example.com 51+5:macro Logon");
  CHECK_EQ(spots("file:///c:/x javascript:x"), "");
}

TEST(hotspots_at_a_place) {
  const ScreenText screen = screen_with("PF3=End report");
  HotspotSettings settings;
  const HotspotFinder finder(settings, KeyboardType::Keyboard3270, {});
  CHECK_EQ(finder.find_at(screen, 0, 6)->action == Action(Key::Pf3), true);
  CHECK_EQ(finder.find_at(screen, 0, 9).has_value(), false);
  CHECK_EQ(finder.find_at(screen, 24, 0).has_value(), false);
  settings.words = true;
  CHECK_EQ(finder.find_at(screen, 0, 9)->action == Action(TypeText{"report"}), true);
  CHECK_EQ(finder.find_at(screen, 1, 9).has_value(), false);
  settings.enter = true;
  CHECK_EQ(finder.find_at(screen, 1, 9)->action == Action(Key::Enter), true);
  CHECK_EQ(finder.find_at(screen, 1, 9)->moves_cursor, true);
}

TEST(response_times) {
  ResponseTime time;
  const ResponseTime::Clock::time_point start{};
  CHECK_EQ(time.update(Inhibit::None, start), false);
  CHECK_EQ(time.update(Inhibit::Wait, start + 1s), false);
  CHECK_EQ(time.update(Inhibit::System, start + 1100ms), false);
  CHECK_EQ(time.update(Inhibit::None, start + 1200ms), true);
  CHECK_EQ(time.update(Inhibit::ProtectedField, start + 1300ms), false);
  CHECK_EQ(time.update(Inhibit::None, start + 1400ms), false);
  CHECK_EQ(time.update(Inhibit::Wait, start + 2s), false);
  CHECK_EQ(time.update(Inhibit::None, start + 2400ms), true);
  // No answer.
  CHECK_EQ(time.update(Inhibit::Wait, start + 3s), false);
  CHECK_EQ(time.update(Inhibit::NotConnected, start + 9s), false);
  CHECK_EQ(time.count(), 2);
  CHECK_EQ(time.last() == 400ms && time.average() == 300ms && time.longest() == 400ms, true);
}

TEST(toolbar_files) {
  for (const auto type : {KeyboardType::Keyboard3270, KeyboardType::KeyboardVt}) {
    ToolbarLayout layout = ToolbarLayout::standard();
    layout.items.insert(layout.items.begin() + 2, ActionButton{"Sign on", RunMacro{"logon"}, {}});
    layout.items.emplace_back(ActionButton{"", TypeText{"a#\"b"}, {}});
    CHECK_EQ(ToolbarLayout::read(IniFile(layout.to_file(type).text()), type) == layout, true);
  }
  const auto read = [](const char* text) { return ToolbarLayout::read(IniFile(text), KeyboardType::Keyboard3270); };
  CHECK_EQ(read("[Profile]\nid=BAR\n").has_value(), false);
  CHECK_EQ(read("[OpenPCOMM]\nToolBarItems=65\n").has_value(), false);
  CHECK_EQ(read("[OpenPCOMM]\nToolBarItems=0\n")->items.size(), 0u);
  // The program ignores a part that it does not know.
  const auto newer = read("[OpenPCOMM]\nToolBarItems=3\n[ToolBar]\nItem1=Copy\nItem2=Future\nItem3=Separator\n");
  CHECK_EQ(newer->items == (std::vector<ToolbarItem>{ToolbarPart::Copy, ToolbarPart::Separator}), true);
}
