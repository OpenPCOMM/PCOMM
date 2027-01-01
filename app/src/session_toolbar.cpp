// SPDX-License-Identifier: AGPL-3.0-only
#include "session_toolbar.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "../res/resource.h"
#include "action_file.h"
#include "toolbar_dialogs.h"

namespace openpcomm {

namespace {

/// A button that the program has.
struct PartButton {
  UINT command;
  const TCHAR* text;
};

// The order is the one of ToolbarPart and of the pictures.
constexpr PartButton kParts[] = {
    {ID_SCREEN_PRINT, _T("PrtScrn")}, {ID_BLOCK_COPY, _T("Copy")},     {ID_BLOCK_PASTE, _T("Paste")},
    {ID_TRANSFER_SEND, _T("Send")},      {ID_TRANSFER_RECEIVE, _T("Recv")},  {ID_VIEW_CURSOR, _T("Display")},
    {ID_VIEW_COLORS, _T("Color")},    {ID_KEYBOARD_SETUP, _T("Map")},  {ID_MACRO_RECORD, _T("Record")},
    {ID_MACRO_STOP, _T("Stop")},      {ID_MACRO_PLAY, _T("Play")},     {ID_MACRO_QUIT, _T("Quit")},
    {ID_CLIPBOARD_VIEW, _T("Clipbrd")}, {ID_HELP_INDEX, _T("Index")},  {ID_SEPARATOR, _T("(Separator)")},
};
static_assert(std::size(kParts) == kToolbarParts);
/// The picture of a button that presses a key or types a text.
constexpr int kKeyPicture = 14;

constexpr SIZE kPicture{26, 24}, kNoPicture{1, 1};
constexpr int kMinimumWidth = 44, kMaximumWidth = 90;

/// Return the number of the picture of an item that is not a separator.
int picture_of(const ToolbarItem& item) {
  if (const auto* part = std::get_if<ToolbarPart>(&item)) {
    return static_cast<int>(*part);
  }
  return std::holds_alternative<RunMacro>(std::get<ActionButton>(item).action) ? static_cast<int>(ToolbarPart::Play)
                                                                              : kKeyPicture;
}

/// Return true if an item is a space between two buttons.
bool is_separator(const ToolbarItem& item) { return item == ToolbarItem(ToolbarPart::Separator); }

}  // namespace

CString toolbar_text(const ToolbarItem& item) {
  const auto* part = std::get_if<ToolbarPart>(&item);
  return part != nullptr ? CString(kParts[static_cast<std::size_t>(*part)].text)
                         : utf8_to_window(std::get<ActionButton>(item).text());
}

// ---------------------------------------------------------------------------
// SessionToolbar

BEGIN_MESSAGE_MAP(SessionToolbar, CToolBar)
  ON_WM_RBUTTONUP()
END_MESSAGE_MAP()

bool SessionToolbar::create(CWnd* parent, const ToolbarLayout& layout, ToolbarStyle style) {
  const bool pictures = style != ToolbarStyle::Text, texts = style != ToolbarStyle::Pictures;
  if (!Create(parent, WS_CHILD | WS_VISIBLE | CBRS_TOP | CBRS_TOOLTIPS | CBRS_FLYBY)) {
    return false;
  }
  const SIZE picture = pictures ? kPicture : kNoPicture;
  const SIZE button{texts ? text_width(layout) : kPicture.cx + 7, !texts ? kPicture.cy + 7 : pictures ? 42 : 22};
  // The toolbar needs the size of the pictures before the pictures.
  SetSizes(button, picture);
  if (pictures && !LoadBitmap(IDR_SESSION)) {
    return false;
  }

  std::vector<UINT> commands;
  for (std::size_t i = 0; i < layout.items.size(); ++i) {
    const auto* part = std::get_if<ToolbarPart>(&layout.items[i]);
    commands.push_back(part != nullptr ? kParts[static_cast<std::size_t>(*part)].command
                                       : ID_TOOLBAR_ACTION_FIRST + static_cast<UINT>(i));
  }
  const int count = static_cast<int>(commands.size());
  if (!SetButtons(commands.data(), count)) {
    return false;
  }
  for (int i = 0; i < count; ++i) {
    const ToolbarItem& item = layout.items[static_cast<std::size_t>(i)];
    if (is_separator(item)) {
      continue;
    }
    SetButtonInfo(i, commands[static_cast<std::size_t>(i)], TBBS_BUTTON, pictures ? picture_of(item) : 0);
    if (texts) {
      SetButtonText(i, toolbar_text(item));
    }
  }
  // A text changes the size of its button, thus set the size again.
  SetSizes(button, picture);
  return true;
}

/// Return the width of the buttons for the longest text.
int SessionToolbar::text_width(const ToolbarLayout& layout) {
  CClientDC dc(this);
  CFont* font = GetFont();
  CFont usual;
  if (font == nullptr) {
    usual.CreateStockObject(DEFAULT_GUI_FONT);
    font = &usual;
  }
  CFont* old = dc.SelectObject(font);
  int width = kMinimumWidth;
  for (const ToolbarItem& item : layout.items) {
    if (!is_separator(item)) {
      width = std::max<int>(width, dc.GetTextExtent(toolbar_text(item)).cx + 8);
    }
  }
  dc.SelectObject(old);
  return std::min(width, kMaximumWidth);
}

int SessionToolbar::full_width() const {
  CRect last;
  if (GetCount() > 0) {
    GetItemRect(GetCount() - 1, &last);
  }
  return last.right;
}

void SessionToolbar::OnRButtonUp(UINT, CPoint point) {
  CMenu menu;
  menu.LoadMenu(IDR_TOOLBAR_MENU);
  ClientToScreen(&point);
  // The frame owns the menu, thus it enables the commands.
  menu.GetSubMenu(0)->TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, point.x, point.y, GetParentFrame());
}

// ---------------------------------------------------------------------------
// ToolbarController

/// Return the toolbar of the settings.
/// @param error  Gets a text for the user if there is an error.
ToolbarLayout ToolbarController::read(CString& error) const {
  return load_action_file(profile_.appearance.toolbar_file, ToolbarLayout::standard(), profile_, folder_(), error);
}

/// Show a problem with a file.
void ToolbarController::show_error(const CString& error) {
  if (!error.IsEmpty()) {
    frame_.MessageBox(error, _T("Tool Bar"), MB_ICONEXCLAMATION);
  }
}

bool ToolbarController::use_settings() {
  CString error;
  layout_ = read(error);
  const bool visible = bar_ == nullptr || bar_->IsWindowVisible();
  // A new window is easier than a change of the pictures and the sizes.
  bar_ = std::make_unique<SessionToolbar>();
  if (!bar_->create(&frame_, layout_, profile_.appearance.toolbar_style)) {
    return false;
  }
  frame_.ShowControlBar(bar_.get(), visible, FALSE);
  show_error(error);
  return true;
}

const Action* ToolbarController::action(UINT id) const {
  const std::size_t index = id - ID_TOOLBAR_ACTION_FIRST;
  const auto* button = index < layout_.items.size() ? std::get_if<ActionButton>(&layout_.items[index]) : nullptr;
  return button != nullptr ? &button->action : nullptr;
}

void ToolbarController::setup() {
  if (ToolbarSetupDialog(profile_, folder_(), &frame_).DoModal() == IDOK) {
    use_settings();
  }
}

void ToolbarController::style() {
  if (ToolbarStyleDialog(profile_, &frame_).DoModal() == IDOK) {
    use_settings();
  }
}

void ToolbarController::load() {
  const CString path = ask_action_file(true, _T("bar"), folder_(), CString(), &frame_);
  if (path.IsEmpty()) {
    return;
  }
  std::string& file = profile_.appearance.toolbar_file;
  const std::string old = std::exchange(file, from_window(path));
  CString error;
  read(error);
  if (error.IsEmpty()) {
    use_settings();
  } else {
    // Keep the toolbar that the user has.
    file = old;
    show_error(action_file_error(path, read_file(path).has_value()));
  }
}

void ToolbarController::save() {
  std::string& file = profile_.appearance.toolbar_file;
  const CString path = ask_action_file(false, _T("bar"), folder_(), to_window(file), &frame_);
  if (path.IsEmpty()) {
    return;
  }
  if (!write_file(path, layout_.to_file(keyboard_of(profile_.type)).text())) {
    show_error(_T("The program cannot write the file ") + path + _T("."));
    return;
  }
  file = from_window(path);
}

}  // namespace openpcomm
