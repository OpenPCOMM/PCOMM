// SPDX-License-Identifier: AGPL-3.0-only
// The toolbar of the session window.
#pragma once

#include <afxwin.h>
#include <afxext.h>

#include <functional>
#include <memory>

#include "openpcomm/profile.h"

namespace openpcomm {

/// Return the text below the picture of an item.
CString toolbar_text(const ToolbarItem& item);

/// A toolbar with the items of a layout.
class SessionToolbar : public CToolBar {
 public:
  /// Make the toolbar with its buttons.
  /// @param parent  The frame.
  /// @param layout  The items.
  /// @param style   What the buttons show.
  /// @return False if there is an error.
  bool create(CWnd* parent, const ToolbarLayout& layout, ToolbarStyle style);
  /// Return the width that shows all buttons, in pixels.
  int full_width() const;

 protected:
  /// Show the menu of the toolbar.
  afx_msg void OnRButtonUp(UINT flags, CPoint point);
  DECLARE_MESSAGE_MAP()

 private:
  int text_width(const ToolbarLayout& layout);
};

/// Shows the toolbar that the settings select, and changes it.
class ToolbarController {
 public:
  /// @param frame    The window of the session.
  /// @param profile  The settings of the session.
  ToolbarController(CFrameWnd& frame, Profile& profile) : frame_(frame), profile_(profile) {}

  /// Set the function that gives the folder for files without a path.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Make the toolbar again from the settings.
  /// @return False if there is an error.
  bool use_settings();
  /// Return the toolbar.
  SessionToolbar& bar() { return *bar_; }
  /// Return the action of a button.
  /// @param id  The command of the button, from ID_TOOLBAR_ACTION_FIRST.
  /// @return nullptr if the button has no action.
  const Action* action(UINT id) const;

  /// Show the setup of the buttons.
  void setup();
  /// Show the setup of the style.
  void style();
  /// Ask for a toolbar file and use it.
  void load();
  /// Write the toolbar to a file and use this file.
  void save();

 private:
  ToolbarLayout read(CString& error) const;
  void show_error(const CString& error);

  CFrameWnd& frame_;
  Profile& profile_;
  std::function<CString()> folder_;
  ToolbarLayout layout_;
  std::unique_ptr<SessionToolbar> bar_;
};

}  // namespace openpcomm
