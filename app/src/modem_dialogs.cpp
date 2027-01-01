// SPDX-License-Identifier: AGPL-3.0-only
#include "modem_dialogs.h"

#include "language.h"

#include <afxdlgs.h>
#include <shlobj.h>

#include <algorithm>

#include "text.h"
#include "transfer_dialogs.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// ModemDialog

BEGIN_MESSAGE_MAP(ModemDialog, CDialog)
  ON_BN_CLICKED(IDC_MODEM_BROWSE, OnBrowseFolder)
END_MESSAGE_MAP()

BOOL ModemDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const ModemProtocol item : {ModemProtocol::Zmodem, ModemProtocol::YmodemG, ModemProtocol::Ymodem,
                                   ModemProtocol::Xmodem1k, ModemProtocol::Xmodem, ModemProtocol::Kermit}) {
    add_item(IDC_MODEM_PROTOCOL, to_window(ModemTransfer::name(item)), static_cast<int>(item));
  }
  select_data(IDC_MODEM_PROTOCOL, static_cast<int>(profile_.transfer.modem.protocol));
  CheckDlgButton(IDC_MODEM_START, profile_.transfer.modem.start_host);
  return TRUE;
}

void ModemDialog::keep_settings() {
  profile_.transfer.modem.protocol = protocol();
  profile_.transfer.modem.start_host = IsDlgButtonChecked(IDC_MODEM_START) != 0;
}

void ModemDialog::OnBrowseFolder() {
  TCHAR path[MAX_PATH] = _T("");
  BROWSEINFO info{};
  info.hwndOwner = m_hWnd;
  info.lpszTitle = tr("Select the folder for the files of the host.");
  info.ulFlags = BIF_RETURNONLYFSDIRS;
  if (LPITEMIDLIST item = SHBrowseForFolder(&info)) {
    if (SHGetPathFromIDList(item, path)) {
      SetDlgItemText(IDC_MODEM_FOLDER, path);
    }
    CoTaskMemFree(item);
  }
}

// ---------------------------------------------------------------------------
// ModemStartDialog

BEGIN_MESSAGE_MAP(ModemStartDialog, ModemDialog)
  ON_CBN_SELCHANGE(IDC_MODEM_PROTOCOL, OnChange)
  ON_BN_CLICKED(IDC_MODEM_START, OnChange)
  ON_EN_CHANGE(IDC_MODEM_HOST, OnChange)
END_MESSAGE_MAP()

BOOL ModemStartDialog::OnInitDialog() {
  ModemDialog::OnInitDialog();
  CheckDlgButton(IDC_MODEM_RESUME, profile_.transfer.modem.resume);
  if (requested_) {
    // The program of the host operates already, and it uses ZMODEM.
    select_data(IDC_MODEM_PROTOCOL, static_cast<int>(ModemProtocol::Zmodem));
    CheckDlgButton(IDC_MODEM_START, FALSE);
    for (const int id : {IDC_MODEM_PROTOCOL, IDC_MODEM_START}) {
      GetDlgItem(id)->EnableWindow(FALSE);
    }
  }
  OnChange();
  return TRUE;
}

void ModemStartDialog::OnChange() {
  GetDlgItem(IDC_MODEM_COMMAND)->EnableWindow(IsDlgButtonChecked(IDC_MODEM_START));
  GetDlgItem(IDC_MODEM_RESUME)->EnableWindow(protocol() == ModemProtocol::Zmodem);
  CString text;
  GetDlgItemText(IDC_MODEM_COMMAND, text);
  if (text == made_) {
    made_ = to_window(usual_command());
    SetDlgItemText(IDC_MODEM_COMMAND, made_);
  }
}

bool ModemStartDialog::refuse(int id, const CString& text) {
  CString title;
  GetWindowText(title);
  MessageBox(text, title, MB_ICONEXCLAMATION);
  GetDlgItem(id)->SetFocus();
  return false;
}

void ModemStartDialog::OnOK() {
  options_.protocol = protocol();
  options_.resume = options_.protocol == ModemProtocol::Zmodem && IsDlgButtonChecked(IDC_MODEM_RESUME);
  options_.command = IsDlgButtonChecked(IDC_MODEM_START) ? from_window(trimmed_text(IDC_MODEM_COMMAND)) : "";
  if (!read_files()) {
    return;
  }
  if (!requested_) {
    keep_settings();
  }
  if (options_.protocol == ModemProtocol::Zmodem) {
    profile_.transfer.modem.resume = options_.resume;
  }
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// ModemSendDialog

BEGIN_MESSAGE_MAP(ModemSendDialog, ModemStartDialog)
  ON_BN_CLICKED(IDC_MODEM_ADD, OnAdd)
  ON_BN_CLICKED(IDC_MODEM_REMOVE, OnRemove)
END_MESSAGE_MAP()

/// Show the files. Each file has the full path.
void ModemSendDialog::show_files() {
  auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_MODEM_FILES));
  list.ResetContent();
  int width = 0;
  CClientDC dc(&list);
  CFont* const old = dc.SelectObject(list.GetFont());
  for (const std::string& file : files_) {
    const CString text = to_window(file);
    list.AddString(text);
    width = std::max(width, static_cast<int>(dc.GetTextExtent(text).cx));
  }
  dc.SelectObject(old);
  list.SetHorizontalExtent(width + 8);
  OnChange();
}

void ModemSendDialog::OnAdd() {
  for (const std::string& file : ask_for_files(folder_, this)) {
    if (std::ranges::find(files_, file) == files_.end()) {
      files_.push_back(file);
    }
  }
  show_files();
}

void ModemSendDialog::OnRemove() {
  auto& list = *static_cast<CListBox*>(GetDlgItem(IDC_MODEM_FILES));
  for (int i = list.GetCount() - 1; i >= 0; --i) {
    if (list.GetSel(i) > 0) {
      files_.erase(files_.begin() + i);
    }
  }
  show_files();
}

/// Return the command. A name with special characters is in quotation marks,
/// thus the shell of the host does not use them.
std::string ModemSendDialog::usual_command() {
  constexpr const char* kSimple = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-";
  std::string name = files_.empty() ? "" : from_window(file_name_of(to_window(files_[0])));
  if (name.find_first_not_of(kSimple) != std::string::npos) {
    std::string quoted = "'";
    for (const char c : name) {
      quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    name = quoted + "'";
  }
  return ModemTransfer::usual_command(protocol(), true, name);
}

bool ModemSendDialog::read_files() {
  if (files_.empty()) {
    return refuse(IDC_MODEM_ADD, tr("Add a file first."));
  }
  if (files_.size() > 1 && !ModemTransfer::moves_many(protocol())) {
    return refuse(IDC_MODEM_FILES,
                  tr("XMODEM sends only one file. Remove the other files, or use a different protocol."));
  }
  options_.send = true;
  options_.files = files_;
  return true;
}

// ---------------------------------------------------------------------------
// ModemReceiveDialog

BOOL ModemReceiveDialog::OnInitDialog() {
  ModemStartDialog::OnInitDialog();
  SetDlgItemText(IDC_MODEM_FOLDER, folder_);
  return TRUE;
}

void ModemReceiveDialog::OnChange() {
  ModemStartDialog::OnChange();
  GetDlgItem(IDC_MODEM_HOST)->EnableWindow(IsDlgButtonChecked(IDC_MODEM_START));
  GetDlgItem(IDC_MODEM_NAME)->EnableWindow(!ModemTransfer::moves_many(protocol()));
}

std::string ModemReceiveDialog::usual_command() {
  return ModemTransfer::usual_command(protocol(), false, from_window(trimmed_text(IDC_MODEM_HOST)));
}

bool ModemReceiveDialog::read_files() {
  const CString folder = trimmed_text(IDC_MODEM_FOLDER);
  const DWORD attributes = ::GetFileAttributes(folder);
  if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    return refuse(IDC_MODEM_FOLDER, tr("This folder is not there. Select a different one."));
  }
  options_.send = false;
  options_.folder = from_window(folder);
  options_.name = from_window(trimmed_text(IDC_MODEM_NAME));
  if (options_.name.empty() && !ModemTransfer::moves_many(protocol())) {
    return refuse(IDC_MODEM_NAME, tr("XMODEM does not send a name. Type a name for the file."));
  }
  return true;
}

// ---------------------------------------------------------------------------
// ModemSettingsDialog

BOOL ModemSettingsDialog::OnInitDialog() {
  ModemDialog::OnInitDialog();
  SetDlgItemText(IDC_MODEM_FOLDER, to_window(profile_.transfer.folder));
  CheckDlgButton(IDC_MODEM_ASK, profile_.transfer.modem.ask);
  return TRUE;
}

void ModemSettingsDialog::OnOK() {
  keep_settings();
  profile_.transfer.folder = from_window(trimmed_text(IDC_MODEM_FOLDER));
  profile_.transfer.modem.ask = IsDlgButtonChecked(IDC_MODEM_ASK) != 0;
  CDialog::OnOK();
}

}  // namespace openpcomm
