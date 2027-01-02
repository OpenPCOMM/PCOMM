// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/keyboard_map.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>
#include <vector>

#include "openpcomm/ascii.h"

namespace openpcomm {

namespace {

constexpr const char* kSection = "Keyboard";
constexpr const char* kOwn = "OpenPCOMM";

// ---------------------------------------------------------------------------
// The layouts, in the format of the files. docs/keyboard.md has the same
// tables for the user.

/// The functions that all layouts for 3270 and 5250 have.
constexpr std::string_view kFieldKeys = R"(
KEY15=[backspace]
KEY16=[tab field]
S-KEY16=[backtab]
KEY43=[enter]
S-KEY43=[newline]
A-KEY43=[screen reverse]
A-S-KEY43=[field reverse]
KEY58=[reset]
A-KEY58=[quit]
KEY75=[insert]
S-KEY75=[dup]
A-KEY75=[pa1]
C-KEY75=[edit-copy]
C-S-KEY75=[edit-paste]
KEY76=[delete char]
S-KEY76=[edit-cut]
C-KEY76=[delete word]
KEY79=[left]
S-KEY79=[mark left]
C-KEY79=[move left]
A-KEY79=[backtab word]
KEY80=[home]
S-KEY80=[field mark]
A-KEY80=[pa2]
C-KEY80=[rule]
KEY81=[erase eof]
S-KEY81=[erase field]
A-KEY81=[erase input]
KEY83=[up]
S-KEY83=[mark up]
C-KEY83=[move up]
A-KEY83=[fast up]
KEY84=[down]
S-KEY84=[mark down]
C-KEY84=[move down]
A-KEY84=[fast down]
S-KEY85=[pa3]
A-KEY85=[jump next]
S-KEY86=[edit-paste]
KEY89=[right]
S-KEY89=[mark right]
C-KEY89=[move right]
A-KEY89=[tab word]
KEY91=[home]
KEY92=[left]
KEY96=[up]
KEY98=[down]
KEY99=[insert]
KEY102=[right]
KEY104=[delete char]
C-KEY104=[delete word]
KEY108=[enter]
KEY110=[sys attn]
S-KEY110=[sys req]
C-KEY116=[record]
C-KEY117=[play]
C-KEY118=[macro pause]
C-KEY120=[cursor select]
C-KEY121=[cursor blink]
KEY126=[clear]
A-KEY15=[edit-undo]
)";

/// Only for a 3270 display.
constexpr std::string_view k3270Keys = R"(
KEY85=[pf7]
KEY86=[pf8]
KEY93=[end field]
KEY64=[newline]
C-KEY122=[rtm]
A-KEY122=[alt cursor]
)";

/// Only for a 5250 display.
constexpr std::string_view k5250Keys = R"(
KEY64=[field exit]
KEY85=[roll down]
KEY86=[roll up]
KEY93=[erase eof]
KEY101=[roll down]
KEY103=[roll up]
KEY105=[field -]
KEY106=[field +]
KEY108=[field exit]
C-KEY43=[newline]
A-KEY112=[help]
C-KEY122=[alt cursor]
C-KEY126=[host print]
A-KEY126=[test request]
)";

/// The edit keys of other Windows programs.
constexpr std::string_view kWindowsKeys = R"(
C-KEY31=[edit-select all]
C-KEY46=[edit-undo]
C-KEY47=[edit-cut]
C-KEY48=[edit-copy]
C-KEY49=[edit-paste]
)";

/// The changes of the classic layout on a 3270 display.
constexpr std::string_view kClassic3270 = R"(
KEY43=[newline]
KEY64=[enter]
KEY85=[none]
KEY86=[none]
)";

/// The changes of the classic layout on a 5250 display.
constexpr std::string_view kClassic5250 = R"(
KEY43=[field exit]
KEY64=[enter]
)";

/// The changes of the combined layout to the one for 5250.
constexpr std::string_view kCombinedKeys = R"(
S-KEY15=[right]
KEY64=[newline]
S-KEY108=[enter]
)";

constexpr std::string_view kVtKeys = R"(
KEY15=[backspace]
KEY16=[tab field]
S-KEY16=[backtab]
KEY43=[enter]
KEY75=[vt insert]
C-KEY75=[edit-copy]
S-KEY75=[edit-paste]
C-S-KEY75=[edit-paste]
KEY76=[vt remove]
S-KEY76=[vt clear page]
KEY79=[left]
S-KEY79=[mark left]
C-KEY79=[move left]
KEY80=[vt find]
C-KEY80=[rule]
KEY81=[vt select]
S-KEY81=[vt edit]
KEY83=[up]
S-KEY83=[mark up]
C-KEY83=[move up]
KEY84=[down]
S-KEY84=[mark down]
C-KEY84=[move down]
KEY85=[vt prev]
S-KEY85=[scroll up]
A-KEY85=[jump next]
KEY86=[vt next]
S-KEY86=[scroll down]
KEY89=[right]
S-KEY89=[mark right]
C-KEY89=[move right]
KEY91=[vt find]
KEY92=[left]
KEY93=[vt select]
KEY96=[up]
KEY98=[down]
KEY99=[vt insert]
KEY101=[vt prev]
KEY102=[right]
KEY103=[vt next]
KEY104=[vt remove]
N-KEY104=[vt numpad period]
KEY105=[vt numpad minus]
KEY106=[vt numpad comma]
KEY108=[vt numpad enter]
KEY110=[vt escape]
A-KEY112=[vt compose]
A-KEY113=[vt answerback]
KEY126=[vt hold]
C-KEY126=[vt break]
)";

/// The place of the digits 0 to 9 on the numeric keypad.
constexpr std::uint8_t kKeypadDigits[] = {99, 93, 98, 103, 92, 97, 102, 91, 96, 101};

/// Read lines of the format of the files.
/// @param text  The lines.
/// @param map   The map to change.
void add_lines(std::string_view text, std::map<KeyChord, Action>& map) {
  while (!text.empty()) {
    const std::size_t end = std::min(text.find('\n'), text.size());
    const std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (const std::size_t equals = line.find('='); equals != std::string_view::npos) {
      map[parse_chord(line.substr(0, equals))] = parse_action(line.substr(equals + 1));
    }
  }
}

/// Add functions that follow each other for the keys F1 to F12.
/// @param chord  The first key.
/// @param first  The function of the first key.
/// @param count  The number of keys.
void add_function_keys(KeyChord chord, Key first, int count, std::map<KeyChord, Action>& map) {
  for (int i = 0; i < count; ++i, ++chord.position) {
    map[chord] = static_cast<Key>(static_cast<int>(first) + i);
  }
}

/// Return the functions of a layout.
std::map<KeyChord, Action> layout_keys(KeyboardType type, KeyboardLayout layout) {
  using position::kF1;
  std::map<KeyChord, Action> map;
  if (type == KeyboardType::KeyboardVt) {
    add_lines(kVtKeys, map);
    add_function_keys({kF1}, Key::KeypadPf1, 4, map);
    add_function_keys({kF1 + 4}, Key::F5, 8, map);
    add_function_keys({kF1 + 4, true}, Key::UserF5, 8, map);
    add_function_keys({kF1, false, true}, Key::F11, 10, map);
    add_function_keys({kF1, true, true}, Key::UserF11, 10, map);
    for (int digit = 0; digit < 10; ++digit) {
      map[{static_cast<std::uint8_t>(kKeypadDigits[digit] | position::kNumLock)}] =
          static_cast<Key>(static_cast<int>(Key::Keypad0) + digit);
    }
    return map;
  }
  const bool has_5250 = type == KeyboardType::Keyboard5250 || layout == KeyboardLayout::Combined;
  add_lines(kFieldKeys, map);
  add_lines(has_5250 ? k5250Keys : k3270Keys, map);
  add_function_keys({kF1}, Key::Pf1, 12, map);
  add_function_keys({kF1, true}, Key::Pf13, 12, map);
  switch (layout) {
    case KeyboardLayout::Standard: add_lines(kWindowsKeys, map); break;
    case KeyboardLayout::Classic: add_lines(has_5250 ? kClassic5250 : kClassic3270, map); break;
    case KeyboardLayout::Combined:
      add_lines(kWindowsKeys, map);
      add_lines(kCombinedKeys, map);
      break;
  }
  return map;
}

// ---------------------------------------------------------------------------
// The names of the keys

/// The names of the keys that can have a function, in the order of the rows
/// of the keyboard.
constexpr std::pair<std::uint8_t, std::string_view> kKeyNames[] = {
    {110, "Esc"}, {112, "F1"}, {113, "F2"}, {114, "F3"}, {115, "F4"}, {116, "F5"}, {117, "F6"}, {118, "F7"},
    {119, "F8"}, {120, "F9"}, {121, "F10"}, {122, "F11"}, {123, "F12"}, {126, "Pause"},
    {1, "`"}, {2, "1"}, {3, "2"}, {4, "3"}, {5, "4"}, {6, "5"}, {7, "6"}, {8, "7"}, {9, "8"}, {10, "9"}, {11, "0"},
    {12, "-"}, {13, "="}, {15, "Backspace"},
    {16, "Tab"}, {17, "Q"}, {18, "W"}, {19, "E"}, {20, "R"}, {21, "T"}, {22, "Y"}, {23, "U"}, {24, "I"}, {25, "O"},
    {26, "P"}, {27, "["}, {28, "]"}, {29, "\\"},
    {31, "A"}, {32, "S"}, {33, "D"}, {34, "F"}, {35, "G"}, {36, "H"}, {37, "J"}, {38, "K"}, {39, "L"}, {40, ";"},
    {41, "'"}, {43, "Enter"},
    {45, "\\ (102 keys)"}, {46, "Z"}, {47, "X"}, {48, "C"}, {49, "V"}, {50, "B"}, {51, "N"}, {52, "M"}, {53, ","},
    {54, "."}, {55, "/"},
    {58, "Left Ctrl"}, {61, "Space"}, {64, "Right Ctrl"},
    {75, "Insert"}, {80, "Home"}, {85, "Page Up"}, {76, "Delete"}, {81, "End"}, {86, "Page Down"}, {83, "Up"},
    {79, "Left"}, {84, "Down"}, {89, "Right"},
    {95, "Keypad /"}, {100, "Keypad *"}, {105, "Keypad -"}, {91, "Keypad Home"}, {96, "Keypad Up"},
    {101, "Keypad Page Up"}, {106, "Keypad +"}, {92, "Keypad Left"}, {97, "Keypad Center"}, {102, "Keypad Right"},
    {93, "Keypad End"}, {98, "Keypad Down"}, {103, "Keypad Page Down"}, {108, "Keypad Enter"}, {99, "Keypad Insert"},
    {104, "Keypad Delete"},
    {99 | position::kNumLock, "Keypad 0"}, {93 | position::kNumLock, "Keypad 1"}, {98 | position::kNumLock, "Keypad 2"},
    {103 | position::kNumLock, "Keypad 3"}, {92 | position::kNumLock, "Keypad 4"}, {97 | position::kNumLock, "Keypad 5"},
    {102 | position::kNumLock, "Keypad 6"}, {91 | position::kNumLock, "Keypad 7"}, {96 | position::kNumLock, "Keypad 8"},
    {101 | position::kNumLock, "Keypad 9"}, {104 | position::kNumLock, "Keypad ."},
};

/// Scan codes that follow each other, for keys that follow each other.
struct ScanRange {
  std::uint8_t scan;
  std::uint8_t count;
  std::uint8_t position;
};
constexpr ScanRange kScans[] = {
    {0x01, 1, 110}, {0x02, 12, 2},   {0x0e, 14, 15}, {0x1c, 1, 43}, {0x1d, 1, 58},  {0x1e, 11, 31},
    {0x29, 1, 1},   {0x2a, 1, 44},   {0x2b, 1, 29},  {0x2c, 10, 46}, {0x36, 1, 57}, {0x37, 1, 100},
    {0x38, 1, 60},  {0x39, 1, 61},   {0x3a, 1, 30},  {0x3b, 10, 112}, {0x45, 1, 126}, {0x46, 1, 125},
    {0x47, 1, 91},  {0x48, 1, 96},   {0x49, 1, 101}, {0x4a, 1, 105}, {0x4b, 1, 92}, {0x4c, 1, 97},
    {0x4d, 1, 102}, {0x4e, 1, 106},  {0x4f, 1, 93},  {0x50, 1, 98}, {0x51, 1, 103}, {0x52, 1, 99},
    {0x53, 1, 104}, {0x56, 1, 45},   {0x57, 2, 122},
};
constexpr ScanRange kExtendedScans[] = {
    {0x1c, 1, 108}, {0x1d, 1, 64}, {0x35, 1, 95}, {0x37, 1, 124}, {0x38, 1, 62}, {0x45, 1, 90},
    {0x46, 1, 126}, {0x47, 1, 80}, {0x48, 1, 83}, {0x49, 1, 85},  {0x4b, 1, 79}, {0x4d, 1, 89},
    {0x4f, 1, 81},  {0x50, 1, 84}, {0x51, 1, 86}, {0x52, 1, 75},  {0x53, 1, 76},
};

/// The names of the layouts in a file, in the order of KeyboardLayout.
constexpr std::string_view kLayoutNames[] = {"Standard", "Classic", "Combined"};

}  // namespace

std::uint8_t key_position(std::uint8_t scan, bool extended) {
  const std::span<const ScanRange> table = extended ? std::span<const ScanRange>(kExtendedScans) : kScans;
  for (const ScanRange& range : table) {
    if (scan >= range.scan && scan < range.scan + range.count) {
      return static_cast<std::uint8_t>(range.position + scan - range.scan);
    }
  }
  return 0;
}

std::uint8_t letter_position(char letter) {
  const auto found = std::ranges::find_if(
      kKeyNames, [letter](const auto& item) { return item.second.size() == 1 && item.second[0] == letter; });
  return found == std::end(kKeyNames) ? 0 : found->first;
}

std::string key_name(std::uint8_t position) {
  const auto found = std::ranges::find(kKeyNames, position, &std::pair<std::uint8_t, std::string_view>::first);
  return found == std::end(kKeyNames) ? std::string() : std::string(found->second);
}

std::span<const std::uint8_t> key_positions() {
  static const auto positions = [] {
    std::array<std::uint8_t, std::size(kKeyNames)> out{};
    std::ranges::transform(kKeyNames, out.begin(), &std::pair<std::uint8_t, std::string_view>::first);
    return out;
  }();
  return positions;
}

std::string chord_name(const KeyChord& chord) {
  return std::string(chord.control ? "Ctrl+" : "") + (chord.alt ? "Alt+" : "") + (chord.shift ? "Shift+" : "") +
         key_name(chord.position);
}

KeyChord parse_chord(std::string_view name) {
  KeyChord out;
  std::uint8_t lock = 0;
  name = ascii::trim(name);
  for (; name.size() > 2 && name[1] == '-'; name.remove_prefix(2)) {
    switch (ascii::lower(name[0])) {
      case 's': out.shift = true; break;
      case 'c': out.control = true; break;
      case 'a': out.alt = true; break;
      case 'n': lock = position::kNumLock; break;
      default: return {};
    }
  }
  if (!ascii::same(name.substr(0, 3), "KEY")) {
    return {};
  }
  name.remove_prefix(3);
  unsigned number = 0;
  const auto result = std::from_chars(name.data(), name.data() + name.size(), number);
  if (result.ec != std::errc{} || result.ptr != name.data() + name.size() || number == 0 || number >= position::kNumLock) {
    return {};
  }
  out.position = static_cast<std::uint8_t>(number | lock);
  return out;
}

std::string chord_text(const KeyChord& chord) {
  return std::string((chord.position & position::kNumLock) != 0 ? "N-" : "") + (chord.control ? "C-" : "") +
         (chord.alt ? "A-" : "") + (chord.shift ? "S-" : "") + "KEY" +
         std::to_string(chord.position & ~position::kNumLock);
}

KeyboardMap::KeyboardMap(KeyboardType type, KeyboardLayout layout, bool bidi)
    : type_(type), layout_(layout), defaults_(layout_keys(type, layout)) {
  if (!bidi) {
    defaults_[{43, false, false, true}] = Command::FullScreen;
  }
}

KeyboardMap KeyboardMap::read(const IniFile& file, KeyboardType type, bool bidi) {
  const std::string name = file.get(kOwn, "Layout", "Classic");
  const auto found = std::ranges::find(kLayoutNames, name);
  KeyboardMap out(type, found == std::end(kLayoutNames)
                            ? KeyboardLayout::Classic
                            : static_cast<KeyboardLayout>(found - std::begin(kLayoutNames)),
                  bidi);
  for (const auto& [key, value] : file.entries(kSection)) {
    if (const KeyChord chord = parse_chord(key); chord.position != 0) {
      out.set(chord, parse_action(value, out.has_controls()));
    }
  }
  return out;
}

IniFile KeyboardMap::to_file(IniFile file) const {
  if (!file.get("Profile", "id")) {
    file.set("Profile", "id", "KMP");
    file.set("Profile", "Description", "");
  }
  file.set(kOwn, "Layout", std::string(kLayoutNames[static_cast<int>(layout_)]));
  // A line that means the same keeps its text.
  std::map<KeyChord, Action> missing = changes_;
  for (const auto& [key, value] : file.entries(kSection)) {
    const KeyChord chord = parse_chord(key);
    if (chord.position == 0) {
      continue;
    }
    if (const auto found = missing.find(chord); found != missing.end() && parse_action(value, has_controls()) == found->second) {
      missing.erase(found);
    } else {
      file.remove(kSection, key);
    }
  }
  for (const auto& [chord, action] : missing) {
    file.set(kSection, chord_text(chord), action_text(action, has_controls()));
  }
  return file;
}

const Action* KeyboardMap::find(const KeyChord& chord) const {
  const auto change = changes_.find(chord);
  const Action* action = change != changes_.end() ? &change->second : find_default(chord);
  return action == nullptr || std::holds_alternative<std::monostate>(*action) ? nullptr : action;
}

const Action* KeyboardMap::find_default(const KeyChord& chord) const {
  const auto found = defaults_.find(chord);
  return found == defaults_.end() ? nullptr : &found->second;
}

KeyChord KeyboardMap::find_chord(const Action& action) const {
  const auto cost = [](const KeyChord& chord) { return chord.shift + 2 * chord.control + 2 * chord.alt; };
  KeyChord best;
  for (const auto* map : {&defaults_, &changes_}) {
    for (const auto& [chord, item] : *map) {
      const bool valid = item == action && find(chord) != nullptr && *find(chord) == action;
      if (valid && (best.position == 0 || cost(chord) < cost(best))) {
        best = chord;
      }
    }
  }
  return best;
}

void KeyboardMap::set(const KeyChord& chord, Action action) {
  const Action* standard = find_default(chord);
  if (standard != nullptr ? *standard == action : std::holds_alternative<std::monostate>(action)) {
    changes_.erase(chord);
  } else {
    changes_[chord] = std::move(action);
  }
}

}  // namespace openpcomm
