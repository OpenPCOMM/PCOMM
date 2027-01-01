// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for file transfer.
#pragma once

#include <afxwin.h>

#include <string>
#include <vector>

#include "../res/resource.h"
#include "dialogs.h"
#include "openpcomm/transfer_settings.h"

namespace openpcomm {

/// Ask the user for files to send.
/// @param folder  The folder that the dialog shows first.
/// @param parent  The owner window.
/// @return The paths. The list is empty if the user canceled the dialog.
std::vector<std::string> ask_for_files(const CString& folder, CWnd* parent);

/// Return the last part of a path.
CString file_name_of(const CString& path);

/// The base class of the dialogs with a list of file pairs: each item has a
/// local name, a host name and a type. The template has the three controls
/// for them, the list, and the buttons Add, Update and Remove.
class TransferItemsDialog : public ProfileDialog {
 protected:
  using ProfileDialog::ProfileDialog;
  BOOL OnInitDialog() override;
  /// Show the items.
  /// @param selected  The place of the item to select, or -1.
  void show_items(int selected);
  /// Return the item in the three controls.
  TransferItem current();
  /// Show an item in the three controls.
  void show(const TransferItem& item);
  /// Examine an item, and tell the user about an error.
  virtual bool accept(const TransferItem& item);
  CListBox& list() { return *static_cast<CListBox*>(GetDlgItem(IDC_TRANSFER_LIST)); }
  afx_msg void OnSelect();
  afx_msg void OnAdd();
  afx_msg void OnUpdateItem();
  afx_msg void OnRemove();
  DECLARE_MESSAGE_MAP()

  std::vector<TransferItem> items_;
  std::size_t maximum_ = 1000;  ///< The largest number of items.
};

/// Selects the files to send or to receive.
class TransferDialog : public TransferItemsDialog {
 public:
  /// @param profile  The settings. The dialog can change the templates.
  /// @param send     True to send.
  /// @param folder   The folder for the local files.
  /// @param parent   The owner window.
  TransferDialog(Profile& profile, bool send, CString folder, CWnd* parent);
  /// Return the files that the user selected.
  const std::vector<TransferItem>& items() const { return items_; }

 protected:
  void OnOK() override;
  afx_msg void OnBrowse();
  afx_msg void OnPasteNames();
  afx_msg void OnTemplates();
  afx_msg void OnOpenList();
  afx_msg void OnSaveList();
  afx_msg void OnFirstName();
  DECLARE_MESSAGE_MAP()

 private:
  void add_all(const std::vector<std::string>& names);

  bool send_;
  CString folder_;
  TransferItem made_;  ///< The names that the program made itself.
};

/// Changes the rules that make the names.
class TransferTemplatesDialog : public TransferItemsDialog {
 public:
  TransferTemplatesDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// Changes the transfer types.
class TransferTypesDialog : public ProfileDialog {
 public:
  TransferTypesDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnSelect();
  afx_msg void OnKeep();
  afx_msg void OnDelete();
  afx_msg void OnOption();
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& list() { return *static_cast<CListBox*>(GetDlgItem(IDC_TYPE_LIST)); }
  void show_types(int selected);
  void show(const TransferType& type);
  bool keep();

  std::vector<TransferType> types_;
};

/// Changes the settings that are the same for all files.
class TransferSettingsDialog : public ProfileDialog {
 public:
  TransferSettingsDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
};

/// Selects the code page of text files, and changes the translation of
/// characters.
class TranslationDialog : public ProfileDialog {
 public:
  TranslationDialog(Profile& profile, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnAdd();
  afx_msg void OnRemove();
  DECLARE_MESSAGE_MAP()

 private:
  CListBox& list() { return *static_cast<CListBox*>(GetDlgItem(IDC_TABLE_LIST)); }
  void show_changes();

  TranslationChanges changes_;
};

}  // namespace openpcomm
