// SPDX-License-Identifier: AGPL-3.0-only
#include "help.h"

#include <algorithm>

#include "../res/resource.h"
#include "language.h"
#include "openpcomm/ascii.h"
#include "text.h"

namespace openpcomm {

const HelpPage* help_page(UINT dialog) {
  const auto found = std::ranges::find(help_pages(), dialog, &HelpPage::dialog);
  return dialog == 0 || found == help_pages().end() ? nullptr : &*found;
}

const HelpPage* help_page(std::string_view name) {
  const auto found = std::ranges::find(help_pages(), name, &HelpPage::name);
  return found == help_pages().end() ? nullptr : &*found;
}

BEGIN_MESSAGE_MAP(HelpWindow, CDialog)
  ON_EN_CHANGE(IDC_HELP_FIND, OnFind)
  ON_LBN_SELCHANGE(IDC_HELP_PAGES, OnPage)
END_MESSAGE_MAP()

HelpWindow& HelpWindow::window() {
  static HelpWindow out;
  return out;
}

void HelpWindow::show(const HelpPage& page) {
  HelpWindow& help = window();
  // A dialog stops the input only for its own parent, thus the help has the
  // desktop as its parent.
  if (help.GetSafeHwnd() == nullptr && !help.Create(IDD_HELP, CWnd::GetDesktopWindow())) {
    return;
  }
  if (const HWND now = ::GetForegroundWindow(); now != help.m_hWnd) {
    help.user_ = now;
  }
  help.SetDlgItemText(IDC_HELP_FIND, _T(""));
  help.fill(&page);
  help.ShowWindow(help.IsIconic() ? SW_RESTORE : SW_SHOWNORMAL);
  help.SetForegroundWindow();
  help.list().SetFocus();
}

void HelpWindow::close() {
  if (window().GetSafeHwnd() != nullptr) {
    window().DestroyWindow();
  }
}

void HelpWindow::OnCancel() {
  DestroyWindow();
  if (::IsWindow(user_)) {
    ::SetForegroundWindow(user_);
  }
}

BOOL HelpWindow::OnInitDialog() {
  Dialog::OnInitDialog();
  const HICON icon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
  SetIcon(icon, TRUE);
  SetIcon(icon, FALSE);
  return TRUE;
}

CListBox& HelpWindow::list() { return *static_cast<CListBox*>(GetDlgItem(IDC_HELP_PAGES)); }

/// Put the pages with the wanted word in the list.
/// @param selected  The page to show, or nullptr for the first one.
void HelpWindow::fill(const HelpPage* selected) {
  CString text;
  GetDlgItemText(IDC_HELP_FIND, text);
  const std::string word = window_to_utf8(text);
  const auto has_word = [&word](std::string_view part) {
    return !std::ranges::search(part, word, [](char a, char b) { return ascii::lower(a) == ascii::lower(b); }).empty();
  };
  CListBox& pages = list();
  pages.ResetContent();
  for (const HelpPage& page : help_pages()) {
    if (word.empty() || has_word(page.title) || has_word(page.text)) {
      const int index = pages.AddString(utf8_to_window(std::string(page.title)));
      pages.SetItemDataPtr(index, const_cast<HelpPage*>(&page));
      if (&page == selected) {
        pages.SetCurSel(index);
      }
    }
  }
  if (pages.GetCurSel() < 0) {
    pages.SetCurSel(0);
  }
  OnPage();
}

void HelpWindow::OnFind() { fill(nullptr); }

void HelpWindow::OnPage() {
  const int index = list().GetCurSel();
  const auto* page = index < 0 ? nullptr : static_cast<const HelpPage*>(list().GetItemDataPtr(index));
  SetDlgItemText(IDC_HELP_TITLE, page == nullptr ? CString() : utf8_to_window(std::string(page->title)));
  SetDlgItemText(IDC_HELP_TEXT, page == nullptr ? CString() : utf8_to_window(std::string(page->text)));
}

}  // namespace openpcomm
