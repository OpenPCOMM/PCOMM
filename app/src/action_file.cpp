// SPDX-License-Identifier: AGPL-3.0-only
#include "action_file.h"

#include <afxdlgs.h>

#include "language.h"

namespace openpcomm {

CString action_file_error(const CString& path, bool read) {
  return read ? tr("A different program made the file %1.", path) : tr("The program cannot read the file %1.", path);
}

CString ask_action_file(bool open, const CString& extension, const CString& folder, const CString& path, CWnd* parent) {
  CFileDialog dialog(open, extension, path.IsEmpty() ? nullptr : static_cast<LPCTSTR>(path),
                     OFN_HIDEREADONLY | (open ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT),
                     tr("Files") + _T(" (*.") + extension + _T(")|*.") + extension + _T("||"), parent);
  dialog.m_ofn.lpstrInitialDir = folder;
  return dialog.DoModal() == IDOK ? dialog.GetPathName() : CString();
}

}  // namespace openpcomm
