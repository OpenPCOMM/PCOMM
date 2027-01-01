// SPDX-License-Identifier: AGPL-3.0-only
// Copy Link: a part of the screen that a different program shows while it
// changes. The programs use DDE.
#pragma once

#include <afxwin.h>
#include <ddeml.h>

#include <functional>
#include <map>
#include <string>
#include <utility>

#include "openpcomm/table.h"

namespace openpcomm {

/// The DDE server of the program. Other programs can read only the parts of
/// the screen that the user selected with Copy Link.
class LinkServer {
 public:
  /// Return the server. There is one for the program.
  static LinkServer& instance();
  ~LinkServer();
  LinkServer(const LinkServer&) = delete;
  LinkServer& operator=(const LinkServer&) = delete;

  /// Permit other programs to read a table.
  /// @param topic  The name of the session.
  /// @param item   The name of the table.
  /// @param read   The function that returns the table as it is now.
  /// @return The name of the link for the clipboard, or an empty text if
  ///         Windows gives an error.
  std::string add(const std::string& topic, const std::string& item, std::function<Table()> read);
  /// Tell the other programs about the tables of a session that changed.
  void update(const std::string& topic);
  /// Remove the tables of a session.
  void remove(const std::string& topic);

 private:
  /// A table that other programs can read.
  struct Item {
    std::function<Table()> read;
    Table last;  ///< The table that the other programs know.
  };
  using Name = std::pair<std::string, std::string>;  ///< The topic and the item.

  LinkServer() = default;
  bool start();
  std::string text_of(HSZ name) const;
  HDDEDATA answer(UINT type, UINT format, HSZ topic, HSZ item);
  static HDDEDATA CALLBACK on_event(UINT type, UINT format, HCONV conversation, HSZ topic, HSZ item, HDDEDATA data,
                                    ULONG_PTR, ULONG_PTR);

  DWORD instance_ = 0;
  std::map<Name, Item> items_;
};

}  // namespace openpcomm
