// SPDX-License-Identifier: AGPL-3.0-only
#include "editor.h"

#include <utility>

#include "language.h"
#include "link_server.h"
#include "policies.h"
#include "text.h"

namespace openpcomm {

Editor::~Editor() { LinkServer::instance().remove(name_); }

void Editor::set_session(Session* session) {
  session_ = session;
  before_.reset();
  rest_.clear();
}

bool Editor::can(Command command) const {
  if (session_ == nullptr || policies().locks(lock_of(command))) {
    return false;
  }
  const bool open = session_->info().inhibit == Inhibit::None;
  const bool has_fields = session_->keyboard() != KeyboardType::KeyboardVt;
  const bool marked = view_.mark().has_value();
  switch (command) {
    case Command::Undo: return before_ || (open && session_->can_undo());
    case Command::Cut:
    case Command::ClearText: return marked && open && has_fields;
    case Command::Copy:
    case Command::CopyAppend: return marked || !settings_.only_marked;
    case Command::CopyLink: return LinkServer::kAvailable && marked;
    case Command::Unmark: return marked;
    case Command::Paste: return open && clipboard_has_text();
    case Command::PasteNext: return open && !rest_.empty();
    default: return true;
  }
}

bool Editor::perform(Command command) {
  // A key can come while the command has no function.
  if (command <= Command::ClearText && !can(command)) {
    return true;
  }
  switch (command) {
    case Command::Undo: undo(); break;
    case Command::Cut:
      if (copy(false)) {
        session_->erase(*view_.mark());
        finish();
      }
      break;
    case Command::ClearText:
      before_.reset();
      session_->erase(*view_.mark());
      finish();
      break;
    case Command::Copy:
    case Command::CopyAppend:
      if (copy(command == Command::CopyAppend)) {
        finish();
      }
      break;
    case Command::CopyLink: copy_link(); break;
    case Command::Paste: paste(clipboard_text(owner_)); break;
    case Command::PasteNext: paste(to_wide(std::exchange(rest_, {}))); break;
    default: return false;
  }
  return true;
}

/// Return a text and the marked block as a table for the clipboard.
ClipboardContent Editor::selected(std::string text) const {
  ClipboardContent out;
  out.text = std::move(text);
  if (view_.mark() && settings_.table.split) {
    const Table table = make_table(session_->screen().characters(*view_.mark()), settings_.table);
    out.sylk = to_sylk(table);
    out.biff3 = to_biff3(table);
  }
  return out;
}

/// Write to the clipboard.
/// @return False if there is an error. Then the user sees a message.
bool Editor::give(const ClipboardContent& content) {
  Before before{clipboard_text(owner_)};
  if (!copy_to_clipboard(owner_, content)) {
    owner_.MessageBox(tr("The program cannot write to the clipboard. Try again."), tr("Copy"), MB_ICONEXCLAMATION);
    return false;
  }
  before_ = std::move(before);
  return true;
}

/// Copy the marked block, or the screen if there is none.
/// @param append  True to put the text after the text of the clipboard.
bool Editor::copy(bool append) {
  const Screen& screen = session_->screen();
  const std::string text = view_.mark() ? screen.text(*view_.mark()) : screen.text();
  std::string old = append ? to_utf8(clipboard_text(owner_)) : std::string();
  if (old.empty()) {
    return give(selected(text));
  }
  // The table has only the new block, thus it does not go to the clipboard.
  return give({.text = old + (old.ends_with('\n') ? "" : "\r\n") + text, .sylk = {}, .biff3 = {}, .link = {}});
}

/// Copy the marked block as a link. The other program then shows changes.
void Editor::copy_link() {
  const Block block = *view_.mark();
  const std::string item = "R" + std::to_string(block.row + 1) + "C" + std::to_string(block.column + 1) + ":R" +
                           std::to_string(block.row + block.rows) + "C" + std::to_string(block.column + block.columns);
  ClipboardContent content = selected(session_->screen().text(block));
  content.link = LinkServer::instance().add(name_, item, [this, block] {
    return session_ == nullptr ? Table() : make_table(session_->screen().characters(block), settings_.table);
  });
  if (content.link.empty()) {
    owner_.MessageBox(tr("Windows cannot make the link."), tr("Copy Link"), MB_ICONEXCLAMATION);
    return;
  }
  has_link_ = true;
  if (give(content)) {
    finish();
  }
}

/// Type text at the cursor or in the marked block.
void Editor::paste(std::wstring_view text) {
  before_.reset();
  const std::string typed = to_utf8(text);
  const std::size_t used = session_->paste(typed, settings_.paste, view_.mark());
  rest_ = typed.substr(used);
  finish();
}

/// Cancel the last edit function in the session and on the clipboard.
void Editor::undo() {
  session_->undo();
  if (const auto before = std::exchange(before_, std::nullopt)) {
    copy_to_clipboard(owner_, {.text = to_utf8(before->text), .sylk = {}, .biff3 = {}, .link = {}});
  }
  on_change_();
}

/// Remove the mark and show the changes after an edit function.
void Editor::finish() {
  if (!settings_.keep_mark) {
    view_.set_mark(std::nullopt);
  }
  on_change_();
}

void Editor::marked() {
  if (settings_.auto_copy && session_ != nullptr) {
    copy(false);
  }
}

void Editor::update_links() const {
  if (has_link_) {
    LinkServer::instance().update(name_);
  }
}

}  // namespace openpcomm
