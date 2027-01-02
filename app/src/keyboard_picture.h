// SPDX-License-Identifier: AGPL-3.0-only
// A picture of a PC keyboard. The user selects a key in it.
#pragma once

#include <afxwin.h>

#include <functional>
#include <vector>

#include "item_window.h"
#include "openpcomm/keyboard_map.h"

namespace openpcomm {

/// Shows the 104 keys. It sends BN_CLICKED to its parent when the user
/// selects a different key.
class KeyboardPicture : public ItemWindow {
 public:
  /// Put the picture in the place of a control of a dialog.
  /// @param dialog   The dialog.
  /// @param id       The number of the control. The picture gets this number.
  /// @param changed  Tells if a key is different from the layout.
  /// @return False if there is an error.
  bool replace(CWnd& dialog, int id, std::function<bool(std::uint8_t)> changed);
  /// Show digits on the numeric keypad.
  void set_num_lock(bool on);
  /// Return the number of the selected key. It includes position::kNumLock.
  std::uint8_t selected() const { return selected_; }

  int accessible_count() const override { return static_cast<int>(caps().size()); }
  AccessibleItem accessible_item(int index) const override;

 protected:
  int selected_item() const override;
  void select_item(int index) override;
  afx_msg void OnPaint();
  afx_msg void OnLButtonDown(UINT flags, CPoint point);
  DECLARE_MESSAGE_MAP()

 private:
  /// The place of a key, in quarters of a key.
  struct Cap {
    std::uint8_t position;
    int left, row, width, rows;
  };
  CRect rect_of(const Cap& cap) const;
  std::uint8_t with_num_lock(std::uint8_t position) const;
  const std::vector<Cap>& caps() const;

  std::function<bool(std::uint8_t)> changed_;
  bool num_lock_ = false;
  std::uint8_t selected_ = position::kEnter;
};

}  // namespace openpcomm
