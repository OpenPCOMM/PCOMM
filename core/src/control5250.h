// SPDX-License-Identifier: AGPL-3.0-only
// The selection fields and the scroll bars.
#pragma once

#include <array>
#include <span>
#include <vector>

#include "openpcomm/field5250.h"
#include "openpcomm/screen5250.h"

namespace openpcomm {

/// The row or the column of positions in which a slider moves. Selection
/// fields and scroll bars have one.
class ScrollTrack {
 public:
  /// The place and the values.
  struct Shape {
    bool horizontal = false;
    int start = 0;            ///< The first position. An arrow can be there.
    int length = 0;           ///< The number of positions with the arrows.
    int columns = 80;         ///< The number of columns of the screen.
    std::uint32_t total = 0;  ///< The number of rows or columns that the host has.
    std::uint32_t first = 0;  ///< The number of them before the display.
    std::uint32_t shown = 0;  ///< The number of them on the display.
  };

  ScrollTrack() = default;
  /// Check the values and make a track.
  explicit ScrollTrack(const Shape& shape);

  /// Use the structure for the characters and the attributes.
  void read_look(ByteView minor, bool color);
  /// Draw the characters. A vertical track also draws the attributes beside
  /// them.
  void draw(Screen5250& screen) const;
  /// Return true if the track has a position.
  bool contains(int position) const { return index_of(position) >= 0; }
  /// Press the mouse button on a position of the track.
  ControlEvent press(int position);
  /// Move the slider with the mouse.
  /// @param from  The position where the user pressed the button.
  /// @param to    The position where the user released it.
  ControlEvent drag(int from, int to);
  /// Return the distance of the last request, as the host receives it.
  Bytes distance() const;
  /// Forget the last request.
  void forget() { distance_ = 0; }

 private:
  int step() const { return shape_.horizontal ? 1 : shape_.columns; }
  int index_of(int position) const;
  int nearest_index(int position) const;
  bool has_arrows() const;
  int shaft_length() const { return shape_.length - 2 * has_arrows(); }
  int slider_length() const;
  int slider_start() const;
  std::uint32_t hidden() const { return shape_.total - shape_.shown; }
  ControlEvent request(bool forward, std::uint32_t distance);

  enum Part { kBack, kForward, kEmpty, kSlider, kPartCount };
  struct Character {
    std::uint8_t code = 0;
    Glyph5250 glyph = Glyph5250::None;
  };

  Shape shape_;
  std::array<Character, kPartCount> parts_{};
  std::uint8_t arrow_attribute_ = 0, shaft_attribute_ = 0;
  std::uint32_t distance_ = 0;
};

/// A control that keeps the structured field that made it. A saved screen
/// has the structured field and the state.
class DefinedControl : public Control5250 {
 public:
  /// The place of a control.
  struct Place {
    int address = 0;  ///< The display address of the structured field.
    ScreenSize size;
    bool color = true;
  };

  /// Use a structured field.
  /// @param place  The place.
  /// @param field  The structured field.
  void define(const Place& place, ByteView field);
  /// Return the field format word that goes with the control.
  virtual std::uint16_t format() const = 0;
  /// Draw the parts that do not change.
  virtual void draw_once(Screen5250& screen) const { static_cast<void>(screen); }

  int address() const override { return place_.address; }
  void archive(Archive& archive, const ScreenSize& size) override;

 protected:
  /// Make the values from the structured field. It throws DataStreamError.
  virtual void build(ByteView field) = 0;
  /// Save or restore what the user changed.
  virtual void archive_state(Archive& archive) = 0;

  int row() const { return place_.address / place_.size.columns; }
  int column() const { return place_.address % place_.size.columns; }
  const Place& place() const { return place_; }

 private:
  Place place_;
  Bytes definition_;
};

/// A menu bar, a group of buttons or a list of choices.
class SelectionField5250 : public DefinedControl {
 public:
  Type type() const override { return Type::Selection; }
  std::uint16_t format() const override;
  /// The address in the data for the host is the position after the attribute.
  int address() const override { return DefinedControl::address() + 1; }
  /// Return true if the structured field is for a display with a mouse.
  static bool is_for_mouse(ByteView field);
  /// Return true if the cursor can be only in input fields.
  bool input_only_cursor() const;

  void draw(Screen5250& screen) const override;
  void draw_once(Screen5250& screen) const override;
  void clear(Screen5250& screen) const override;
  int snap(int position) const override;
  Bytes data() const override;
  bool contains(int position) const override;
  std::optional<int> cursor_position(bool last) const override;

  ControlEvent key(Key key, int cursor) override;
  ControlEvent type_character(char32_t character, int cursor, const CodePage& codepage) override;
  ControlEvent press(int position, int cursor) override;
  ControlEvent drag(int from, int to) override;
  void erase() override;
  void forget_scroll() override { track_.forget(); }
  bool on_unlock() override;
  std::uint8_t cancel_aid() const override;

 protected:
  void build(ByteView field) override;
  void archive_state(Archive& archive) override;

 private:
  /// One choice.
  struct Choice {
    Bytes text;  ///< An empty text is a space in the list.
    bool unavailable = false;
    bool selected = false;
    bool no_cursor = false;
    std::uint8_t scroll = 0;  ///< The cursor keys that ask the host for more choices.
    bool new_row = false;
    int mnemonic = -1;        ///< The index of a character in the text.
    int button_end = 0;       ///< The index of the last character of a button.
    std::uint8_t aid = 0;
    int start = 0;  ///< The position after the attribute.
    int row = 0;

    bool accepts_cursor() const { return !text.empty() && !no_cursor; }
  };

  void read_choice(ByteView minor);
  void read_attributes(ByteView minor);
  void read_indicators(ByteView minor);
  void lay_out();
  void check() const;

  bool has_indicators() const;
  bool is_menu_bar() const;
  bool is_button() const;
  bool is_multiple() const;
  bool is_pull_down() const;
  bool in_one_row() const;
  bool auto_enter() const;
  int lead() const { return has_indicators() ? 3 : 1; }
  int choice_at(int position) const;
  int end_of(const Choice& choice) const;
  int pitch() const;
  std::uint8_t attribute_of(const Choice& choice, bool has_cursor) const;
  void draw_choice(Screen5250& screen, const Choice& choice) const;

  ControlEvent move_to(int index) const;
  ControlEvent select(int index, bool toggle);
  ControlEvent deselect(int index);
  ControlEvent arrow(Key key, int index) const;
  ControlEvent step(int index, int direction) const;

  /// The order of the attributes in the structured field.
  enum Attribute {
    kCursorAvailable, kCursorSelected, kCursorUnavailable, kAvailable, kSelected, kUnavailable, kIndicator,
    kUnavailableIndicator, kAttributeCount,
  };
  struct Indicator {
    std::uint8_t code = 0;
    Glyph5250 glyph = Glyph5250::None;
  };

  std::uint8_t flags_[3] = {};
  std::uint8_t type_ = 0, indicator_type_ = 0, technique_ = 0;
  int text_size_ = 0, rows_ = 0, columns_ = 0, padding_ = 0;
  std::uint8_t select_character_ = 0, cancel_aid_ = 0;
  std::array<std::uint8_t, kAttributeCount> attributes_{};
  Indicator off_, on_;
  std::uint8_t unavailable_character_ = 0;
  Bytes separator_;  ///< The structure of the line below a menu bar.
  std::vector<Choice> choices_;
  bool has_track_ = false;
  ScrollTrack track_;
};

/// A scroll bar that is not a part of a selection field.
class ScrollBar5250 : public DefinedControl {
 public:
  Type type() const override { return Type::ScrollBar; }
  std::uint16_t format() const override;
  void draw(Screen5250& screen) const override;
  void clear(Screen5250& screen) const override;
  Bytes data() const override { return track_.distance(); }
  bool contains(int position) const override { return track_.contains(position); }
  std::optional<int> cursor_position(bool) const override { return std::nullopt; }
  ControlEvent press(int position, int cursor) override;
  ControlEvent drag(int from, int to) override;
  void forget_scroll() override { track_.forget(); }

 protected:
  void build(ByteView field) override;
  void archive_state(Archive&) override {}

 private:
  ControlEvent with_cursor(ControlEvent event, int position) const;

  std::uint8_t flags_ = 0;
  bool horizontal() const;
  int size_ = 0;
  ScrollTrack track_;
};

/// Make or change a control and its field.
/// @param screen   The screen that changes.
/// @param address  The display address.
/// @param field    The structured field.
/// @param control  The new control.
void define_control(Screen5250& screen, int address, ByteView field, std::shared_ptr<DefinedControl> control);

}  // namespace openpcomm
