// SPDX-License-Identifier: AGPL-3.0-only
// The keyboard of a VT terminal: the bytes that each key sends. The codes
// are in chapter 3 of the VT220 Programmer Reference Manual.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openpcomm/bytes.h"
#include "openpcomm/keyboard.h"

namespace openpcomm {

/// The sets of 8-bit characters that a VT host can use.
enum class VtEncoding : std::uint8_t {
  Ascii,             ///< Only 7-bit characters.
  DecMultinational,  ///< The set of the VT220.
  Latin1,            ///< ISO 8859-1.
  Latin9,            ///< ISO 8859-15, which has the euro sign.
  Utf8,
};

/// Change a byte from the host to a character.
/// @param encoding  The set. For UTF-8, the function knows only ASCII.
/// @param byte      The byte.
/// @return U+FFFD if the set has no character with this code.
char32_t vt_decode(VtEncoding encoding, std::uint8_t byte);

/// Change a character to the bytes for the host.
/// @param encoding   The set.
/// @param character  The character.
/// @return No value if the set does not have the character.
std::optional<Bytes> vt_encode(VtEncoding encoding, char32_t character);

/// Return the control character for Ctrl and a key.
/// @param character  The character of the key without Ctrl.
/// @return No value if the combination has no function.
std::optional<char32_t> vt_control(char32_t character);

/// Makes one character from two, for example e and ' to é.
class VtCompose {
 public:
  /// Find the character for two others.
  /// @return No value if there is no such character.
  static std::optional<char32_t> find(char32_t first, char32_t second);

  /// Start a sequence. The next two characters go to type().
  void start() { state_ = State::First; }
  /// Stop the sequence without a result.
  void cancel() { state_ = State::Off; }
  /// Return true if the next character is a part of a sequence.
  bool active() const { return state_ != State::Off; }
  /// Use the next character.
  /// @return The result after the second character. It is 0 if the two
  ///         characters make no other. No value after the first character.
  std::optional<char32_t> type(char32_t character);

 private:
  enum class State : std::uint8_t { Off, First, Second };
  State state_ = State::Off;
  char32_t first_ = 0;
};

/// The texts that the host defined for the function keys (DECUDK).
class VtUserKeys {
 public:
  /// The number of bytes for the texts of all keys.
  static constexpr std::size_t kCapacity = 256;

  /// Load texts. If the keys are locked, the function does nothing. An
  /// error in the string stops the load, and the keys before it stay.
  /// @param definitions  Items in the format number/text, with the text in
  ///                     hexadecimal digits and a semicolon between items.
  /// @param clear        True to clear all keys first.
  /// @param lock         True to lock the keys after the load.
  void load(std::string_view definitions, bool clear, bool lock);
  /// Let the host change the keys again.
  void unlock() { locked_ = false; }
  /// Return true if the host cannot change the keys.
  bool locked() const { return locked_; }
  /// Remove all texts. The lock stays.
  void clear() { texts_ = {}; }
  /// Return the text of a key.
  /// @param number  The number of the function key, 1 to 20.
  const Bytes& text(int number) const { return texts_[static_cast<std::size_t>(number - 1)]; }

 private:
  bool load_item(std::string_view item);

  std::array<Bytes, 20> texts_;
  bool locked_ = false;
};

/// Changes keys to the bytes for the host.
class VtKeyboard {
 public:
  /// The terminal that the keyboard acts as.
  enum class Level : std::uint8_t { Vt52, Vt100, Vt200 };
  /// The modes that change the codes. The host can set most of them.
  struct Modes {
    Level level = Level::Vt200;
    bool eight_bit_controls = false;  ///< Send CSI and SS3 as one byte (S8C1T).
    bool application_cursor = false;  ///< DECCKM
    bool application_keypad = false;  ///< DECKPAM
    bool new_line = false;            ///< LNM: Return sends CR LF.
    bool backspace_is_delete = true;  ///< DECBKM reset: Backspace sends DEL.
    VtEncoding encoding = VtEncoding::DecMultinational;
  };

  Modes modes;
  VtUserKeys user_keys;

  /// Return the bytes of a key. The result is empty if the key sends
  /// nothing at this level.
  Bytes key(Key key) const;
  /// Return the bytes of a character.
  /// @return No value if the host cannot get the character.
  std::optional<Bytes> character(char32_t character) const { return vt_encode(modes.encoding, character); }

 private:
  Bytes control(char introducer, std::string_view rest) const;
  Bytes cursor_key(char letter) const;
  Bytes keypad_key(char numeric, char letter) const;
  Bytes function_key(int number) const;
  Bytes editing_key(int number) const;
  Bytes return_key() const;
};

}  // namespace openpcomm
