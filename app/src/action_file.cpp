// SPDX-License-Identifier: AGPL-3.0-only
#include "action_file.h"

#include <afxdlgs.h>

namespace openpcomm {

CString action_file_error(const CString& path, bool read) {
  return (read ? _T("A different program made the file ") : _T("The program cannot read the file ")) + path + _T(".");
}

CString ask_action_file(bool open, const CString& extension, const CString& folder, const CString& path, CWnd* parent) {
  CFileDialog dialog(open, extension, path.IsEmpty() ? nullptr : static_cast<LPCTSTR>(path),
                     OFN_HIDEREADONLY | (open ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT),
                     _T("Files (*.") + extension + _T(")|*.") + extension + _T("||"), parent);
  dialog.m_ofn.lpstrInitialDir = folder;
  return dialog.DoModal() == IDOK ? dialog.GetPathName() : CString();
}

}  // namespace openpcomm
