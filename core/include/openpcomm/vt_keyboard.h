// SPDX-License-Identifier: AGPL-3.0-only
// The keyboard of a VT terminal: the bytes that each key sends. The codes
// are in chapter 3 of the VT220 Programmer Reference Manual.
#pragma once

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
  /// @return The result after the second character. It is U+FFFD if the two
  ///         characters make no other. No value after the first character.
  std::optional<char32_t> type(char32_t character);

 private:
  enum class State : std::uint8_t { Off, First, Second };
  State state_ = State::Off;
  char32_t first_ = 0;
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

  /// Return the bytes of a key. The result is empty if the key sends
  /// nothing at this level. The screen has the texts for the keys UserF1 to
  /// UserF20, because the host loads them.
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
