// SPDX-License-Identifier: AGPL-3.0-only
#include "window_dialogs.h"

#include <afxdlgs.h>

#include <array>

#include "../res/resource.h"
#include "app.h"
#include "language.h"
#include "text.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// WindowSetupDialog

namespace {

/// A check box and its value in the settings.
struct WindowOption {
  int id;
  bool& value;
};

/// Return the check boxes of the window settings.
/// @param look  The settings that the boxes show or change.
std::array<WindowOption, 8> window_options(Appearance& look) {
  return {{{IDC_TITLE_LETTER, look.title_letter}, {IDC_TITLE_SIZE, look.title_size}, {IDC_TITLE_HOST, look.title_host},
           {IDC_SHOW_MENU_BAR, look.menu_bar}, {IDC_SHOW_TOOLBAR, look.toolbar}, {IDC_SHOW_STATUS_BAR, look.status_bar},
           {IDC_FULL_SCREEN, look.full_screen}, {IDC_FULL_SCREEN_BARS, look.full_screen_bars}}};
}

}  // namespace

BEGIN_MESSAGE_MAP(WindowSetupDialog, CDialog)
  ON_BN_CLICKED(IDC_BROWSE_ICON, OnBrowse)
END_MESSAGE_MAP()

WindowSetupDialog::WindowSetupDialog(Profile& profile, CString folder, CWnd* parent)
    : ProfileDialog(IDD_WINDOW_SETUP, profile, parent), folder_(std::move(folder)) {}

BOOL WindowSetupDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  Appearance& look = profile_.appearance;
  SetDlgItemText(IDC_WINDOW_TITLE, utf8_to_window(look.title));
  SetDlgItemText(IDC_ICON_FILE, to_window(look.icon_file));
  for (const auto& [id, value] : window_options(look)) {
    CheckDlgButton(id, value);
  }
  return TRUE;
}

void WindowSetupDialog::OnOK() {
  Appearance& look = profile_.appearance;
  look.title = window_to_utf8(trimmed_text(IDC_WINDOW_TITLE));
  look.icon_file = from_window(trimmed_text(IDC_ICON_FILE));
  for (const auto& [id, value] : window_options(look)) {
    value = IsDlgButtonChecked(id) != 0;
  }
  CDialog::OnOK();
}

void WindowSetupDialog::OnBrowse() {
  CFileDialog dialog(TRUE, _T("ico"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST, tr("Icons (*.ico)|*.ico||"), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    SetDlgItemText(IDC_ICON_FILE, dialog.GetPathName());
  }
}

// ---------------------------------------------------------------------------
// QuickConnectDialog

QuickConnectDialog::QuickConnectDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_QUICK_CONNECT, profile, parent) {}

BOOL QuickConnectDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetDlgItemText(IDC_QUICK_HOST, to_window(profile_.host));
  SetDlgItemInt(IDC_QUICK_PORT, static_cast<UINT>(profile_.port), FALSE);
  SetDlgItemText(IDC_QUICK_LU, to_window(profile_.lu_names));
  return TRUE;
}

void QuickConnectDialog::OnOK() {
  const CString host = trimmed_text(IDC_QUICK_HOST);
  const UINT port = GetDlgItemInt(IDC_QUICK_PORT, nullptr, FALSE);
  if (host.IsEmpty() || port < 1 || port > 65535) {
    MessageBox(host.IsEmpty() ? tr("Type the name or the address of the host.") : tr("Type a port from 1 to 65535."),
               tr("Quick Connect"), MB_ICONEXCLAMATION);
    GetDlgItem(host.IsEmpty() ? IDC_QUICK_HOST : IDC_QUICK_PORT)->SetFocus();
    return;
  }
  profile_.host = from_window(host);
  profile_.port = static_cast<int>(port);
  profile_.lu_names = from_window(trimmed_text(IDC_QUICK_LU));
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// ViewSetupDialog

BEGIN_MESSAGE_MAP(ViewSetupDialog, CDialog)
  ON_BN_CLICKED(IDC_VIEW_SAVE, OnSave)
  ON_BN_CLICKED(IDC_VIEW_SHOW, OnShow)
  ON_BN_CLICKED(IDC_VIEW_DELETE, OnDelete)
  ON_CBN_EDITCHANGE(IDC_VIEW_NAME, OnSelection)
  ON_CBN_SELCHANGE(IDC_VIEW_NAME, OnSelection)
END_MESSAGE_MAP()

ViewSetupDialog::ViewSetupDialog(CWnd* parent) : Dialog(IDD_VIEW_SETUP, parent) {}

BOOL ViewSetupDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const WindowViews views = app().views();
  show_names(views.all().empty() ? std::string() : views.all().front().name);
  return TRUE;
}

/// Fill the list again.
/// @param selected  The name that the field shows.
void ViewSetupDialog::show_names(const std::string& selected) {
  auto& names = *static_cast<CComboBox*>(GetDlgItem(IDC_VIEW_NAME));
  names.ResetContent();
  for (const WindowView& view : app().views().all()) {
    names.AddString(utf8_to_window(view.name));
  }
  SetDlgItemText(IDC_VIEW_NAME, utf8_to_window(selected));
  OnSelection();
}

/// Return the name that the field shows.
std::string ViewSetupDialog::name() {
  CString out;
  auto& names = *static_cast<CComboBox*>(GetDlgItem(IDC_VIEW_NAME));
  // The field gets the text of a new selection only after the message.
  if (const MSG* message = GetCurrentMessage();
      message->message == WM_COMMAND && HIWORD(message->wParam) == CBN_SELCHANGE && names.GetCurSel() >= 0) {
    names.GetLBText(names.GetCurSel(), out);
  } else {
    names.GetWindowText(out);
  }
  out.TrimLeft();
  out.TrimRight();
  return window_to_utf8(out);
}

void ViewSetupDialog::OnSelection() {
  const std::string selected = name();
  const WindowViews views = app().views();
  const BOOL known = views.find(selected) != nullptr;
  GetDlgItem(IDC_VIEW_SAVE)->EnableWindow(!selected.empty());
  GetDlgItem(IDC_VIEW_SHOW)->EnableWindow(known);
  GetDlgItem(IDC_VIEW_DELETE)->EnableWindow(known);
}

void ViewSetupDialog::OnSave() {
  WindowViews views = app().views();
  const std::string selected = name();
  if (!views.set({selected, app().window_states()})) {
    MessageBox(tr("There are already %1 views. Delete one before you save the next.", static_cast<int>(WindowViews::kMax)),
               tr("Setup View"), MB_ICONEXCLAMATION);
    return;
  }
  if (!app().save_views(views)) {
    MessageBox(tr("The program cannot write the file."), tr("Setup View"), MB_ICONEXCLAMATION);
  }
  show_names(selected);
}

void ViewSetupDialog::OnShow() { app().use_view(name()); }

void ViewSetupDialog::OnDelete() {
  WindowViews views = app().views();
  views.remove(name());
  app().save_views(views);
  show_names("");
}

}  // namespace openpcomm
