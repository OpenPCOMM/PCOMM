// SPDX-License-Identifier: AGPL-3.0-only
// Tells a screen reader what a window shows that the program paints itself.
#pragma once

#include <afxwin.h>

#include <memory>
#include <string>

namespace openpcomm {

/// A part of a window, for example a button or a row of the screen.
struct AccessibleItem {
  /// What the part is.
  enum class Role { Text, Button };

  Role role = Role::Text;
  std::string name;         ///< The text that the screen reader says, in UTF-8.
  std::string description;  ///< More information, or an empty text.
  CRect place;              ///< The place in the window.
  bool selected = false;
  bool enabled = true;
};

/// The content of a window for a screen reader. Each part has a number from 0.
class AccessibleContent {
 public:
  AccessibleContent();
  virtual ~AccessibleContent();
  AccessibleContent(const AccessibleContent&) = delete;
  AccessibleContent& operator=(const AccessibleContent&) = delete;

  /// Return the name of the window, in UTF-8.
  virtual std::string accessible_name() const = 0;
  /// Return the full text of the window, or an empty text.
  virtual std::string accessible_value() const { return {}; }
  /// Return the number of parts.
  virtual int accessible_count() const = 0;
  /// Return a part.
  virtual AccessibleItem accessible_item(int index) const = 0;
  /// Return the part that gets the keys while the window has them, or -1.
  virtual int accessible_focus() const = 0;
  /// Do the usual action of a part: press it or select it.
  virtual void press_accessible(int /*index*/) {}

 protected:
  /// Answer WM_GETOBJECT.
  /// @param window  The window with this content.
  /// @param out     Gets the result of the message.
  /// @return False if Windows must answer.
  bool answer_get_object(CWnd& window, WPARAM wparam, LPARAM lparam, LRESULT& out);
  /// Tell the screen reader that the text of a part changed.
  static void tell_changed(const CWnd& window, int index);
  /// Tell the screen reader that a different part gets the keys.
  static void tell_focus(const CWnd& window, int index);

 private:
  /// The objects that a screen reader has keep this pointer. It is empty
  /// after this content goes away.
  std::shared_ptr<AccessibleContent*> self_;
};

/// Adds the content for a screen reader to a window.
/// @tparam Base  CWnd or a class that has it as its base.
template <typename Base>
class WithAccessibility : public Base, public AccessibleContent {
 public:
  using Base::Base;

 protected:
  LRESULT WindowProc(UINT message, WPARAM wparam, LPARAM lparam) override {
    constexpr UINT kGetObject = 0x003d;  // Not all systems have the name WM_GETOBJECT.
    LRESULT out = 0;
    if (message == kGetObject && answer_get_object(*this, wparam, lparam, out)) {
      return out;
    }
    return Base::WindowProc(message, wparam, lparam);
  }
};

}  // namespace openpcomm
