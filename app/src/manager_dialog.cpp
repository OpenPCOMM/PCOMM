// SPDX-License-Identifier: AGPL-3.0-only
#include "manager_dialog.h"

#include <afxdlgs.h>
#include <shlobj.h>

#include "../res/resource.h"
#include "app.h"
#include "language.h"
#include "openpcomm/profile.h"
#include "session_frame.h"
#include "text.h"

namespace openpcomm {

BEGIN_MESSAGE_MAP(ManagerDialog, CDialog)
  ON_BN_CLICKED(IDC_NEW, OnNew)
  ON_BN_CLICKED(IDC_START, OnStart)
  ON_LBN_DBLCLK(IDC_PROFILES, OnStart)
  ON_BN_CLICKED(IDC_CHANGE_FOLDER, OnChangeFolder)
  ON_BN_CLICKED(IDC_SHOW, OnShow)
  ON_LBN_DBLCLK(IDC_SESSIONS, OnShow)
  ON_BN_CLICKED(IDC_STOP, OnStop)
  ON_BN_CLICKED(IDC_SAVE_GROUP, OnSaveGroup)
  ON_LBN_SELCHANGE(IDC_PROFILES, OnSelection)
  ON_LBN_SELCHANGE(IDC_SESSIONS, OnSelection)
  ON_WM_COPYDATA()
  ON_COMMAND(ID_APP_EXIT, OnExit)
END_MESSAGE_MAP()

BOOL ManagerDialog::create() { return Create(IDD_MANAGER, CWnd::GetDesktopWindow()); }

BOOL ManagerDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetWindowText(title());
  const HICON icon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
  SetIcon(icon, TRUE);
  SetIcon(icon, FALSE);
  refresh();
  return TRUE;
}

void ManagerDialog::refresh() {
  const CString folder = app().folder();
  SetDlgItemText(IDC_FOLDER, folder);
  CListBox& profiles = list(IDC_PROFILES);
  profiles.ResetContent();
  for (const TCHAR* pattern : {_T("*.ws"), _T("*.opg")}) {
    for (const CString& name : files_in(folder, pattern)) {
      profiles.AddString(name);
    }
  }
  CListBox& sessions = list(IDC_SESSIONS);
  sessions.ResetContent();
  for (SessionFrame* session : app().sessions()) {
    sessions.SetItemDataPtr(sessions.AddString(session->summary()), session);
  }
  OnSelection();
}

/// Return the numbers of the selected items of a list.
std::vector<int> ManagerDialog::selection(int id) {
  CListBox& box = list(id);
  std::vector<int> out(static_cast<std::size_t>(std::max(box.GetSelCount(), 0)));
  if (!out.empty()) {
    box.GetSelItems(static_cast<int>(out.size()), out.data());
  }
  return out;
}

std::vector<SessionFrame*> ManagerDialog::selected_sessions() {
  std::vector<SessionFrame*> out;
  for (const int index : selection(IDC_SESSIONS)) {
    out.push_back(static_cast<SessionFrame*>(list(IDC_SESSIONS).GetItemDataPtr(index)));
  }
  return out;
}

void ManagerDialog::OnSelection() {
  const BOOL session = !selection(IDC_SESSIONS).empty();
  GetDlgItem(IDC_START)->EnableWindow(!selection(IDC_PROFILES).empty());
  GetDlgItem(IDC_SHOW)->EnableWindow(session);
  GetDlgItem(IDC_STOP)->EnableWindow(session);
  const BOOL free = !policies().locks(Lock::Profiles);
  GetDlgItem(IDC_SAVE_GROUP)->EnableWindow(free && list(IDC_SESSIONS).GetCount() > 0);
  GetDlgItem(IDC_NEW)->EnableWindow(free);
  GetDlgItem(IDC_CHANGE_FOLDER)->EnableWindow(free && policies().folder().empty());
}

void ManagerDialog::OnNew() { app().new_session(this); }

void ManagerDialog::OnStart() {
  std::vector<CString> paths;
  for (const int index : selection(IDC_PROFILES)) {
    CString name;
    list(IDC_PROFILES).GetText(index, name);
    paths.push_back(app().folder() + kPathSeparator + name);
  }
  for (const CString& path : paths) {
    app().start(path, this);
  }
}

void ManagerDialog::OnChangeFolder() {
  TCHAR path[MAX_PATH] = _T("");
  BROWSEINFO info{};
  info.hwndOwner = m_hWnd;
  info.lpszTitle = tr("Select the folder that has the session profiles.");
  info.ulFlags = BIF_RETURNONLYFSDIRS;
  if (LPITEMIDLIST item = SHBrowseForFolder(&info)) {
    if (SHGetPathFromIDList(item, path)) {
      app().set_folder(path);
      refresh();
    }
    CoTaskMemFree(item);
  }
}

void ManagerDialog::OnShow() {
  for (SessionFrame* session : selected_sessions()) {
    if (session->IsIconic()) {
      session->ShowWindow(SW_RESTORE);
    }
    session->SetForegroundWindow();
  }
}

void ManagerDialog::OnStop() {
  for (SessionFrame* session : selected_sessions()) {
    session->SendMessage(WM_CLOSE);
  }
}

void ManagerDialog::OnSaveGroup() {
  // Without a selection, the group has all sessions.
  std::vector<SessionFrame*> members = selected_sessions();
  if (members.empty()) {
    members = app().sessions();
  }
  CFileDialog dialog(FALSE, _T("opg"), nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
                     tr("Session groups (*.opg)|*.opg||"), this);
  const CString folder = app().folder();
  dialog.m_ofn.lpstrInitialDir = folder;
  SessionGroup group;
  for (SessionFrame* session : members) {
    // A group has the paths of the profiles, thus each session needs one.
    if (session->path().IsEmpty() && !session->save()) {
      return;
    }
    group.profiles.push_back(from_window(session->path()));
  }
  if (dialog.DoModal() != IDOK) {
    return;
  }
  if (!write_file(dialog.GetPathName(), group.to_file().text())) {
    MessageBox(tr("The program cannot write the file."), title(), MB_ICONEXCLAMATION);
  }
  refresh();
}

BOOL ManagerDialog::OnCopyData(CWnd*, COPYDATASTRUCT* data) {
  // A second start of the program sends its profile here. An empty path asks
  // only for this window.
  const CString path(static_cast<LPCTSTR>(data->lpData), static_cast<int>(data->cbData / sizeof(TCHAR)));
  if (path.IsEmpty()) {
    app().show_manager();
  } else {
    app().start(path, this);
  }
  return TRUE;
}

void ManagerDialog::OnCancel() {
  ShowWindow(SW_HIDE);
  app().sessions_changed();
}

void ManagerDialog::OnExit() { app().close_all(); }

}  // namespace openpcomm
