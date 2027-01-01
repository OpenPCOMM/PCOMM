// SPDX-License-Identifier: AGPL-3.0-only
// The start of the program.
#include <afxwin.h>

#include "../res/resource.h"

namespace {

/// The main window.
class MainFrame : public CFrameWnd {};

/// The program object. MFC uses the one instance of this class.
class OpenPcommApp : public CWinApp {
 public:
  /// Make the main window.
  /// @return TRUE if the window is open.
  BOOL InitInstance() override {
    auto* frame = new MainFrame;
    m_pMainWnd = frame;
    if (!frame->LoadFrame(IDR_MAINFRAME)) {
      return FALSE;
    }
    frame->ShowWindow(m_nCmdShow);
    frame->UpdateWindow();
    return TRUE;
  }
};

OpenPcommApp app;

}  // namespace
