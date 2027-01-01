// SPDX-License-Identifier: AGPL-3.0-only
#include "session_toolbar.h"

#include "../res/resource.h"

namespace openpcomm {

namespace {

/// The text of a button.
struct Label {
  UINT command;
  const TCHAR* text;
};

// The resource IDR_SESSION gives the order of the buttons.
constexpr Label kLabels[] = {
    {ID_SCREEN_PRINT, _T("PrtScrn")}, {ID_EDIT_COPY, _T("Copy")},         {ID_EDIT_PASTE, _T("Paste")},
    {ID_LATER_SEND, _T("Send")},      {ID_LATER_RECEIVE, _T("Recv")},     {ID_VIEW_CURSOR, _T("Display")},
    {ID_VIEW_COLORS, _T("Color")},    {ID_KEYBOARD_SETUP, _T("Map")},          {ID_LATER_RECORD, _T("Record")},
    {ID_LATER_STOP, _T("Stop")},      {ID_LATER_PLAY, _T("Play")},        {ID_LATER_QUIT, _T("Quit")},
    {ID_CLIPBOARD_VIEW, _T("Clipbrd")}, {ID_HELP_INDEX, _T("Index")},
};

constexpr SIZE kPicture{26, 24}, kButton{44, 42};

}  // namespace

bool SessionToolbar::create(CWnd* parent) {
  if (!Create(parent, WS_CHILD | WS_VISIBLE | CBRS_TOP | CBRS_TOOLTIPS | CBRS_FLYBY) || !LoadToolBar(IDR_SESSION)) {
    return false;
  }
  for (const Label& label : kLabels) {
    SetButtonText(CommandToIndex(label.command), label.text);
  }
  // A text changes the size of its button, thus set the size last.
  SetSizes(kButton, kPicture);
  return true;
}

int SessionToolbar::full_width() const {
  CRect last;
  GetItemRect(GetCount() - 1, &last);
  return last.right;
}

}  // namespace openpcomm
