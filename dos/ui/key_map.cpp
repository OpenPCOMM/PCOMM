// SPDX-License-Identifier: AGPL-3.0-only
#include "key_map.h"

#include <algorithm>

namespace openpcomm::dos {

namespace {

/// Scan codes of the BIOS that follow each other. With Shift, Ctrl or Alt,
/// the BIOS gives some keys a code of its own.
struct ScanRange {
  std::uint8_t scan;
  std::uint8_t count;
  std::uint8_t position;  ///< The number of the first key.
};
constexpr ScanRange kSpecialScans[] = {
    // F1 to F10 with Shift, Ctrl and Alt, then F11 and F12 in pairs.
    {0x54, 10, 112}, {0x5e, 10, 112}, {0x68, 10, 112}, {0x85, 2, 122}, {0x87, 2, 122}, {0x89, 2, 122}, {0x8b, 2, 122},
    // Ctrl with the keys for the cursor.
    {0x73, 1, 79}, {0x74, 1, 89}, {0x75, 1, 81}, {0x76, 1, 86}, {0x77, 1, 80}, {0x84, 1, 85}, {0x8d, 1, 83},
    {0x91, 1, 84}, {0x92, 1, 75}, {0x93, 1, 76},
    // Alt with the same keys.
    {0x97, 1, 80}, {0x98, 1, 83}, {0x99, 1, 85}, {0x9b, 1, 79}, {0x9d, 1, 89}, {0x9f, 1, 81}, {0xa0, 1, 84},
    {0xa1, 1, 86}, {0xa2, 1, 75}, {0xa3, 1, 76},
};

constexpr KeyName kNames3270[] = {
    {Key::Enter, "&Enter"}, {Key::Clear, "&Clear"}, {Key::Reset, "&Reset"}, {Key::Attention, "&Attn"},
    {Key::SysReq, "&SysReq"}, {Key::Pa1, "PA&1"}, {Key::Pa2, "PA&2"}, {Key::Pa3, "PA&3"},
    {Key::EraseEndOfField, "Erase to end of &field"}, {Key::EraseInput, "Erase &input"},
    {Key::Duplicate, "&Dup"}, {Key::FieldMark, "Field &mark"}, {Key::CursorSelect, "Cursor se&lect"}};
constexpr KeyName kNames5250[] = {
    {Key::Enter, "&Enter"}, {Key::Clear, "&Clear"}, {Key::Reset, "&Reset"}, {Key::Attention, "&Attn"},
    {Key::SysReq, "&SysReq"}, {Key::FieldExit, "Field e&xit"}, {Key::FieldPlus, "Field &plus"},
    {Key::FieldMinus, "Field &minus"}, {Key::Help, "&Help"}, {Key::Print, "Prin&t"}, {Key::RollUp, "Roll &up"},
    {Key::RollDown, "Roll d&own"}, {Key::Pa1, "PA&1"}, {Key::Pa2, "PA&2"}, {Key::Pa3, "PA&3"},
    {Key::EraseEndOfField, "Erase to end of &field"}, {Key::EraseInput, "Erase &input"}, {Key::Duplicate, "&Dup"},
    {Key::TestRequest, "Test re&quest"}};

}  // namespace

KeyChord chord_of(const KeyPress& press) {
  KeyChord out{0, press.modifiers.shift, press.modifiers.control, press.modifiers.alt};
  constexpr std::uint8_t kKeypadScan = 0xe0;
  if (press.scan == 0) {
    // This is Ctrl+Pause, or a character that the user typed with Alt and
    // its number.
    out.position = press.character == 0 ? position::kPause : 0;
  } else if (press.scan == kKeypadScan) {
    // The Enter key and the / key of the numeric keypad.
    out.position = key_position(press.character == '/' ? 0x35 : 0x1c, true);
  } else if (const auto special = std::ranges::find_if(kSpecialScans, [&](const ScanRange& range) {
               return press.character == 0 && press.scan >= range.scan && press.scan < range.scan + range.count;
             }); special != std::end(kSpecialScans)) {
    out.position = static_cast<std::uint8_t>(special->position + press.scan - special->scan);
  } else {
    out.position = key_position(press.scan, press.extended);
    const bool digit = (press.character >= '0' && press.character <= '9') || press.character == '.';
    if (press.scan >= scan::kHome && digit) {
      out.position |= position::kNumLock;
    }
  }
  return out;
}

KeyChord chord_of(bool right) { return {right ? position::kRightControl : position::kLeftControl}; }

void add_dos_keys(KeyboardMap& map) {
  constexpr KeyChord kControlHome{80, false, true}, kControlPause{position::kPause, false, true};
  if (!map.is_changed(kControlHome)) {
    map.set(kControlHome, Key::Clear);
  }
  if (map.find(kControlPause) == nullptr) {
    map.set(kControlPause, Key::Clear);
  }
  map.set({position::kPause}, {});
}

std::span<const KeyName> key_names(KeyboardType keyboard) {
  return keyboard == KeyboardType::Keyboard5250 ? std::span<const KeyName>(kNames5250)
                                                : std::span<const KeyName>(kNames3270);
}

std::string shortcut(Key key, const KeyboardMap& map) { return chord_name(map.find_chord(key)); }

}  // namespace openpcomm::dos
