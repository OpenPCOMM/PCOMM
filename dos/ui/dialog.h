// SPDX-License-Identifier: AGPL-3.0-only
// Dialogs with text, fields and buttons.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "layer.h"

namespace openpcomm::dos {

/// A field that the user can change. Each type of field inherits from this
/// class.
class Field {
 public:
  explicit Field(std::string label) : label_(std::move(label)) {}
  virtual ~Field() = default;
  Field(const Field&) = delete;
  Field& operator=(const Field&) = delete;

  const std::string& label() const { return label_; }
  /// Return the number of columns of the value.
  virtual int width() const = 0;
  /// Draw the value.
  /// @param focused  True if the field gets the keys.
  /// @return The column of the text cursor, if the field has one.
  virtual std::optional<int> draw(Surface& surface, int row, int column, bool focused) const = 0;
  /// Use a key.
  /// @return False if the field has no function for it.
  virtual bool handle(const KeyPress& key) = 0;
  /// Do the function of a click on the value.
  virtual void click() {}

 private:
  std::string label_;
};

/// A line of text.
class TextField : public Field {
 public:
  /// @param label    The label.
  /// @param value    The value. The field writes the changes to it.
  /// @param width    The number of visible characters.
  /// @param hidden   True to show a password as stars.
  /// @param maximum  The largest number of characters.
  TextField(std::string label, std::string& value, int width, bool hidden = false, std::size_t maximum = 255);

  int width() const override { return width_; }
  std::optional<int> draw(Surface& surface, int row, int column, bool focused) const override;
  bool handle(const KeyPress& key) override;

 private:
  std::string& value_;
  int width_;
  bool hidden_;
  std::size_t maximum_;
  std::size_t cursor_;
};

/// One of a list of values.
class ChoiceField : public Field {
 public:
  /// @param label    The label.
  /// @param index    The number of the value. The field writes the changes to it.
  /// @param choices  The texts of the values.
  ChoiceField(std::string label, int& index, std::vector<std::string> choices);

  int width() const override { return width_ + 4; }
  std::optional<int> draw(Surface& surface, int row, int column, bool focused) const override;
  bool handle(const KeyPress& key) override;
  void click() override { step(1); }

 private:
  void step(int count);

  int& index_;
  std::vector<std::string> choices_;
  int width_ = 0;
};

/// A box for yes or no.
class CheckField : public Field {
 public:
  /// @param label  The label.
  /// @param value  The value. The field writes the changes to it.
  CheckField(std::string label, bool& value) : Field(std::move(label)), value_(value) {}

  int width() const override { return 3; }
  std::optional<int> draw(Surface& surface, int row, int column, bool focused) const override;
  bool handle(const KeyPress& key) override;
  void click() override { value_ = !value_; }

 private:
  bool& value_;
};

/// A dialog. Enter does the function of the selected button, and Esc closes
/// the dialog. Tab and the arrow keys move between the fields.
class Dialog : public Layer {
 public:
  /// Checks the values of the dialog.
  /// @return The text of an error, or an empty text if the values are correct.
  using Check = std::function<std::string()>;

  /// @param title  The title.
  /// @param text   The lines above the fields.
  explicit Dialog(std::string title, std::vector<std::string> text = {});

  /// Add a field.
  /// @param arguments  The arguments of the constructor of the field.
  template <typename Type, typename... Arguments>
  Dialog& add(Arguments&&... arguments) {
    fields_.push_back(std::make_unique<Type>(std::forward<Arguments>(arguments)...));
    return *this;
  }
  /// Add a button.
  /// @param label   The label. The character after "&" is the hot key.
  /// @param action  The function to do after the dialog closes.
  /// @param check   The function that checks the values first.
  Dialog& button(std::string label, Action action = nullptr, Check check = nullptr);
  /// Keep an object, for example the values, until the dialog and its
  /// actions end.
  Dialog& keep(std::shared_ptr<void> data) {
    data_ = std::move(data);
    return *this;
  }

  std::optional<Cursor> draw(Surface& surface) override;
  void handle(const Event& event) override;

  /// Make a dialog with a text and the button OK.
  static std::unique_ptr<Dialog> message(std::string title, std::vector<std::string> text);

 private:
  struct Button {
    std::string label;
    Action action;
    Check check;
  };

  void handle_key(const KeyPress& key);
  void handle_mouse(const MouseInput& mouse);
  void move_focus(int step);
  void press(std::size_t button);
  int field_row(std::size_t field) const;
  int button_column(std::size_t button) const;
  bool on_button() const { return focus_ >= fields_.size(); }

  std::string title_;
  std::vector<std::string> text_;
  std::vector<std::unique_ptr<Field>> fields_;
  std::vector<Button> buttons_;
  std::shared_ptr<void> data_;
  std::string error_;
  std::size_t focus_ = 0;  ///< A field, or a button after the fields.
  Rect area_;
  int value_column_ = 0;
};

/// Divide text into lines at the spaces.
/// @param text   The text.
/// @param width  The largest length of a line.
std::vector<std::string> wrap_text(const std::string& text, std::size_t width);

}  // namespace openpcomm::dos
