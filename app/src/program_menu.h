// SPDX-License-Identifier: AGPL-3.0-only
// The menus that a different program adds to the window of a session.
#pragma once

#include <afxwin.h>

#include <functional>
#include <map>
#include <vector>

#include "openpcomm/dde_topic.h"

namespace openpcomm {

class SessionFrame;

/// The menus of one program. The program can change only its own menus. They
/// go away with the object.
class ProgramMenu : public DdeMenu {
 public:
  /// @param frame  The window of the session. It can close before the object.
  explicit ProgramMenu(SessionFrame& frame);
  ~ProgramMenu() override;

  std::uint32_t create() override;
  bool change(const DdeMenuChange& change) override;
  void enable(bool enable) override;
  bool active() override;
  void set_select_handler(std::function<void(std::uint32_t)> handler) override { on_select_ = std::move(handler); }

 private:
  /// A command in a menu of the program.
  struct Command {
    HMENU menu = nullptr;
    std::uint32_t number = 0;  ///< The number that the program uses.
  };

  HMENU own_popup(std::uint32_t number) const;
  UINT add_command(HMENU menu, std::uint32_t number);
  int place_of(HMENU menu, const DdeMenuChange& change) const;
  bool is_own(HMENU menu, int place) const;
  void selected(UINT id);

  SessionFrame& frame_;
  HMENU bar_;
  std::vector<HMENU> popups_;
  std::map<UINT, Command> commands_;  ///< For each command of the window.
  std::function<void(std::uint32_t)> on_select_;
};

}  // namespace openpcomm
