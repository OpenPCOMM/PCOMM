// SPDX-License-Identifier: AGPL-3.0-only
// The edit functions of a session window: cut, copy, paste and undo.
#pragma once

#include <afxwin.h>

#include <functional>
#include <optional>
#include <string>

#include "clipboard.h"
#include "openpcomm/profile.h"
#include "openpcomm/session.h"
#include "terminal_view.h"

namespace openpcomm {

/// Moves text between a session and the clipboard.
class Editor {
 public:
  /// @param owner  The window that owns the content of the clipboard.
  /// @param view   The view, which has the marked block.
  /// @param name   The name of the session for links.
  Editor(CWnd& owner, TerminalView& view, std::string name)
      : owner_(owner), view_(view), name_(std::move(name)) {}
  ~Editor();

  /// Select the session. The editor does not own it.
  void set_session(Session* session);
  /// Change the settings.
  void set_settings(const EditSettings& settings) { settings_ = settings; }
  /// Set the function to call after the session changed.
  void set_change_handler(std::function<void()> handler) { on_change_ = std::move(handler); }

  /// Do a command of the menu Edit.
  /// @return False if this is a different command.
  bool perform(Command command);
  /// Return true if a command of the menu Edit has a function now.
  bool can(Command command) const;
  /// Do the steps after the user marked a block with the mouse.
  void marked();
  /// Tell the programs that have a link to the screen about changes.
  void update_links() const;

 private:
  /// The content of the clipboard before an edit function.
  struct Before {
    std::wstring text;
  };

  ClipboardContent selected(std::string text) const;
  bool give(const ClipboardContent& content);
  bool copy(bool append);
  void copy_link();
  void paste(std::wstring_view text);
  void undo();
  void finish();

  CWnd& owner_;
  TerminalView& view_;
  std::string name_;
  Session* session_ = nullptr;
  EditSettings settings_;
  std::function<void()> on_change_;
  std::optional<Before> before_;
  std::string rest_;       ///< The text that the last paste did not use.
  bool has_link_ = false;  ///< The user copied a link.
};

}  // namespace openpcomm
