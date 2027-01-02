// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the connections with SNA.
#pragma once

#include "dialogs.h"
#include "openpcomm/sna_nodes.h"

namespace openpcomm {

/// The parameters of an SNA connection: the node, the unit and the host.
class SnaDialog : public ProfileDialog {
 public:
  SnaDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnPeer();
  DECLARE_MESSAGE_MAP()

 private:
  bool read_names(SnaSettings& sna);
  void show_hex(int id, int value, const TCHAR* format);
  std::optional<int> read_hex(int id, int lowest, int highest);
  void refuse(int id, const CString& message);

  std::vector<std::string> adapters_;  ///< The names for the library, in the order of the list.
};

/// Shows the nodes of the program and their units.
class SnaStatusDialog : public Dialog {
 public:
  /// @param nodes   The nodes of the program.
  /// @param parent  The owner window.
  SnaStatusDialog(const sna::NodeTable& nodes, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  afx_msg void OnTimer(UINT_PTR id);
  DECLARE_MESSAGE_MAP()

 private:
  void show();

  const sna::NodeTable& nodes_;
  CString text_;  ///< The text in the window.
};

}  // namespace openpcomm
