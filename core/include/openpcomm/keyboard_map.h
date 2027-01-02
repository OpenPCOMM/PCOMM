// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the keys of a PC keyboard, and the keyboard files.
#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>

#include "openpcomm/action.h"
#include "openpcomm/ini_file.h"

namespace openpcomm {

/// The numbers of the keys on a keyboard with 104 keys. A number is for a
/// place on the keyboard, and not for the character on the key.
namespace position {
inline constexpr std::uint8_t kDigit1 = 2, kBackspace = 15, kTab = 16, kEnter = 43, kLeftControl = 58, kSpace = 61,
                              kRightControl = 64, kKeypad7 = 91, kKeypadPeriod = 104, kKeypadEnter = 108, kEscape = 110,
                              kF1 = 112, kPause = 126;
/// The keypad gives a digit, because Num Lock is on. This is a part of the
/// number of the key.
inline constexpr std::uint8_t kNumLock = 0x80;
}  // namespace position

/// A key and the other keys that are down at the same time.
struct KeyChord {
  std::uint8_t position = 0;
  bool shift = false;
  bool control = false;
  bool alt = false;
  auto operator<=>(const KeyChord&) const = default;
};

/// Return the number of a key.
/// @param scan      The scan code of a PC keyboard, set 1.
/// @param extended  True for a key that has the prefix E0.
/// @return 0 if the keyboard has no such key.
std::uint8_t key_position(std::uint8_t scan, bool extended);
/// Return the number of the key for a letter on a United States keyboard.
/// @param letter  A letter from A to Z.
std::uint8_t letter_position(char letter);
/// Return the name of a key for the user. The name is from a United States
/// keyboard.
/// @param position  The number of the key.
/// @return An empty text if the user cannot give a function to the key.
std::string key_name(std::uint8_t position);
/// Return the name of a key with the other keys, for example Ctrl+Shift+F1.
std::string chord_name(const KeyChord& chord);
/// Return the numbers of all keys that can have a function.
std::span<const std::uint8_t> key_positions();

/// The sets of functions that come with the program.
enum class KeyboardLayout : std::uint8_t {
  Standard,  ///< Enter sends, and Ctrl+C, Ctrl+X and Ctrl+V are as in other programs.
  Classic,   ///< As on a terminal: the right Ctrl key sends.
  Combined,  ///< One standard layout for 3270 and 5250 sessions.
};

/// The function of each key. A file contains only the keys that are
/// different from a layout.
class KeyboardMap {
 public:
  KeyboardMap() : KeyboardMap(KeyboardType::Keyboard3270, KeyboardLayout::Standard) {}
  /// Make the map of a layout.
  /// @param type    The type of keyboard that the session needs.
  /// @param layout  The layout. A VT keyboard has only one.
  /// @param bidi    True for a session with Arabic or Hebrew. Then Alt+Enter
  ///                changes the direction of the screen, else its size.
  KeyboardMap(KeyboardType type, KeyboardLayout layout, bool bidi = false);

  /// Read a keyboard file. A file from a different program starts from the
  /// classic layout.
  /// @param type  The type of keyboard that the session needs.
  /// @param bidi  True for a session with Arabic or Hebrew.
  static KeyboardMap read(const IniFile& file, KeyboardType type, bool bidi = false);
  /// Return the file for the map.
  /// @param file  The file before the change. Its other lines stay.
  IniFile to_file(IniFile file = {}) const;

  /// Return the function of a key, or nullptr if it has none.
  const Action* find(const KeyChord& chord) const;
  /// Return the function of a key in the layout, or nullptr.
  const Action* find_default(const KeyChord& chord) const;
  /// Find a key that has a function. A key without Shift, Ctrl and Alt comes
  /// first.
  /// @return The position 0 if no key has the function.
  KeyChord find_chord(const Action& action) const;
  /// Return true if the function of a key is not the one of the layout.
  bool is_changed(const KeyChord& chord) const { return changes_.contains(chord); }
  /// Give a function to a key.
  void set(const KeyChord& chord, Action action);
  /// Give a key the function of the layout.
  void reset(const KeyChord& chord) { changes_.erase(chord); }

  /// Return the type of keyboard.
  KeyboardType type() const { return type_; }
  /// Return true if a text can have control characters.
  bool has_controls() const { return type_ == KeyboardType::KeyboardVt; }
  /// Return the layout that the map starts from.
  KeyboardLayout layout() const { return layout_; }
  /// Return the keys that are different from the layout.
  const std::map<KeyChord, Action>& changes() const { return changes_; }
  bool operator==(const KeyboardMap& other) const = default;

 private:
  KeyboardType type_;
  KeyboardLayout layout_;
  std::map<KeyChord, Action> defaults_;
  std::map<KeyChord, Action> changes_;
};

/// Read the name of a key in a file, for example S-KEY43.
/// @return The position 0 if the name is not correct.
KeyChord parse_chord(std::string_view name);
/// Return the name of a key for a file.
std::string chord_text(const KeyChord& chord);

}  // namespace openpcomm
