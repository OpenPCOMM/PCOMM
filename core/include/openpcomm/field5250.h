// SPDX-License-Identifier: AGPL-3.0-only
// The input fields of a 5250 screen and their properties.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"

namespace openpcomm {

class Archive;
class CodePage;
class Screen5250;

/// The bits of a field format word.
namespace ffw {
inline constexpr std::uint16_t kBypass = 0x2000, kDuplicate = 0x1000, kModified = 0x0800, kShiftMask = 0x0700,
                               kAutoEnter = 0x0080, kFieldExitRequired = 0x0040, kMonocase = 0x0020,
                               kMandatoryEnter = 0x0008, kAdjustMask = 0x0007;
}  // namespace ffw

/// The types of field control words: the first byte of the word.
namespace fcw {
inline constexpr std::uint8_t kResequence = 0x80, kPen = 0x81, kIdeographic = 0x82, kTransparent = 0x84,
                              kForwardEdge = 0x85, kContinued = 0x86, kProgression = 0x88, kHighlight = 0x89,
                              kPointer = 0x8a, kSelfCheck = 0xb1;
/// The second byte of X'82': only two-byte characters, the same with their
/// marks outside the field, one type of character, or a mixture.
inline constexpr std::uint8_t kTypeMask = 0xe0, kPure = 0x20, kEither = 0x40, kOpen = 0x80;
/// The second byte of X'86' that selects word wrap.
inline constexpr std::uint8_t kWordWrap = 0x80;
}  // namespace fcw

/// The characters that a field accepts.
enum class Shift5250 : std::uint8_t {
  Alpha,
  AlphaOnly,
  Numeric,
  NumericOnly,
  Katakana,
  DigitsOnly,
  InputOutput,
  SignedNumeric,
};

/// What occurs with the text when the user leaves a field.
enum class Adjust5250 : std::uint8_t { None = 0, RightZero = 5, RightBlank = 6, MandatoryFill = 7 };

/// The place of a field in a continued field.
enum class Segment5250 : std::uint8_t { None = 0, First = 1, Last = 2, Middle = 3 };

/// What a key or a mouse button does to a control.
struct ControlEvent {
  bool handled = false;        ///< False if the terminal does the usual function.
  bool changed = false;        ///< True if the data for the host changed.
  std::optional<int> cursor;   ///< The new position of the cursor.
  std::uint8_t aid = 0;        ///< The code to send to the host, or 0.
  int error = 0;               ///< The operator error, or 0.
};

/// A part of the display that operates as one field but is not a text:
/// a selection field or a scroll bar.
class Control5250 {
 public:
  /// The types of controls, for a saved screen.
  enum class Type : std::uint8_t { None, Selection, ScrollBar };

  virtual ~Control5250() = default;
  virtual Type type() const = 0;
  /// Write the control to the screen. The cursor can change how it looks.
  virtual void draw(Screen5250& screen) const = 0;
  /// Clear the positions of the control.
  virtual void clear(Screen5250& screen) const = 0;
  /// Return the position of the field address that the host receives.
  virtual int address() const = 0;
  /// Return the data that the host receives.
  virtual Bytes data() const = 0;
  /// Return true if the control uses a position of the screen.
  virtual bool contains(int position) const = 0;
  /// Return the position for the cursor when it enters the control.
  /// @param last  True to enter at the end.
  /// @return No value if the cursor cannot enter.
  virtual std::optional<int> cursor_position(bool last) const = 0;
  /// Return the correct position for a cursor that an arrow key moved into
  /// the control.
  virtual int snap(int position) const { return position; }
  /// Save or restore the values.
  /// @param archive  The archive.
  /// @param size     The size of the screen.
  virtual void archive(Archive& archive, const ScreenSize& size) = 0;

  /// Do a key.
  /// @param key     The key.
  /// @param cursor  The position of the cursor. It is in the control.
  virtual ControlEvent key(Key key, int cursor);
  /// Type a character.
  /// @param character  The character.
  /// @param cursor     The position of the cursor. It is in the control.
  /// @param codepage   The host code page.
  virtual ControlEvent type_character(char32_t character, int cursor, const CodePage& codepage);
  /// Press the left mouse button.
  /// @param position  The position of the mouse.
  /// @param cursor    The position of the cursor.
  virtual ControlEvent press(int position, int cursor);
  /// Release the left mouse button after it moved.
  /// @param from  The position where the user pressed the button.
  /// @param to    The position where the user released it.
  virtual ControlEvent drag(int from, int to);
  /// Remove the selections of the user.
  virtual void erase() {}
  /// Forget the distance of the last scroll request.
  virtual void forget_scroll() {}
  /// Learn that the host unlocked the keyboard.
  /// @return True if the control changed.
  virtual bool on_unlock() { return false; }
  /// Return the code for a mouse click at a different place, or 0.
  virtual std::uint8_t cancel_aid() const { return 0; }

  /// Make an empty control of a type.
  static std::shared_ptr<Control5250> make(Type type);
};

/// One input field, or one part of a continued field.
struct InputField5250 {
  int start = 0;  ///< The first position after the attribute.
  int length = 0;
  std::uint16_t format = 0;  ///< The field format word.
  std::uint8_t attribute = 0x20;
  std::vector<std::uint16_t> controls;  ///< The field control words.
  std::shared_ptr<Control5250> control;  ///< Empty for a text field.

  int end() const { return start + length; }
  bool contains(int position) const { return position >= start && position < end(); }
  bool has(std::uint16_t bit) const { return format & bit; }
  bool bypass() const { return has(ffw::kBypass); }
  bool modified() const { return has(ffw::kModified); }
  Shift5250 shift() const { return static_cast<Shift5250>((format & ffw::kShiftMask) >> 8); }
  Adjust5250 adjust() const { return static_cast<Adjust5250>(format & ffw::kAdjustMask); }
  bool is_signed() const { return shift() == Shift5250::SignedNumeric; }
  /// Return true if the text moves to the right when the user leaves.
  bool right_adjust() const {
    return is_signed() || adjust() == Adjust5250::RightZero || adjust() == Adjust5250::RightBlank;
  }

  /// Return the second byte of the first control word of a type.
  /// @param type  A value from the namespace fcw.
  std::optional<std::uint8_t> control_word(std::uint8_t type) const;
  /// Return the place in a continued field.
  Segment5250 segment() const;
  /// Return true if words stay in one line.
  bool word_wrap() const;
  /// Return true if a light pen or the Cursor Select key can select the field.
  bool pen() const;
  /// Return the field as a program sees it.
  ShownField shown() const;
  /// Return true if only special devices can write to the field.
  bool input_output() const { return shift() == Shift5250::InputOutput; }

  /// Save or restore the values.
  /// @param archive  The archive.
  /// @param size     The size of the screen.
  void archive(Archive& archive, const ScreenSize& size);
};

}  // namespace openpcomm
