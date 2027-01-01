// SPDX-License-Identifier: AGPL-3.0-only
// The DOS program: the sessions, the menus and the main loop.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "console.h"
#include "layer.h"
#include "menu.h"
#include "openpcomm/connection.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/profile.h"
#include "terminal_painter.h"

namespace openpcomm::dos {

/// The parts of the program that depend on the computer.
struct Environment {
  /// Makes the connection for a session.
  std::function<std::unique_ptr<Link>(const Profile&)> make_link;
  /// Returns the cause if the computer has no network, or an empty text.
  std::function<std::string()> network_problem;
  /// The directory with the profiles.
  std::string folder = ".";
};

/// Runs all sessions. One session is on the display, and the other sessions
/// continue to get data from their hosts.
class Program {
 public:
  using Clock = Connection::Clock;
  static constexpr int kMaxSessions = 26;

  /// @param console      The console. It must exist longer than the program.
  /// @param environment  The parts that depend on the computer.
  Program(Console& console, Environment environment);

  /// Open a profile in a new session.
  /// @param path  The path of the file.
  void open_profile(const std::string& path);
  /// Ask for a profile or for a new session, if no session is open.
  void start();
  /// Do the work that is possible now: move the data, use the events and
  /// show the result.
  /// @param now  The time.
  /// @return False if there was no work.
  bool step(Clock::time_point now);
  /// Return true after the user ended the program.
  bool finished() const { return finished_; }

 private:
  /// One session and its profile.
  struct Slot {
    char letter = 'A';
    std::string path;  ///< Empty for a session that has no file.
    IniFile file;
    Profile saved;     ///< The settings in the file.
    Profile profile;   ///< The settings now.
    std::unique_ptr<Connection> connection;
    KeyboardMap keyboard;  ///< The functions of the keys.
  };

  // The display.
  void draw();
  void select_mode();
  void show(int slot);
  std::string status_text(const Slot& slot) const;
  void push(std::unique_ptr<Layer> layer);
  void message(const std::string& title, const std::string& text);
  bool perform(Slot& slot, const Action* action);
  void load_keyboard(Slot& slot);

  // The events.
  void handle(const Event& event);
  void handle_session(const Event& event);
  void open_first_menu();
  void open_menu(char key);
  std::vector<Menu> menus();

  // The sessions.
  Slot* current() { return slots_.empty() ? nullptr : slots_[current_].get(); }
  void add_session(std::string path, IniFile file, Profile profile);
  void make_connection(Slot& slot);
  void connect(Slot& slot);
  void disconnect(Slot& slot);
  void close_session(int slot, Layer::Action next);
  void remove_session(int slot);

  // The commands of the menus.
  void new_session();
  void choose_profile();
  void edit_session(const Profile& profile, const std::string& title, std::function<void(Profile)> use);
  void configure();
  void save(Slot& slot, Layer::Action next = nullptr);
  void save_as(Slot& slot, Layer::Action next = nullptr);
  bool write_profile(Slot& slot);
  void change_trace();
  void exit();
  void close_all();
  void show_keys();
  void show_about();
  std::string full_path(const std::string& name) const;

  Console& console_;
  Environment environment_;
  std::vector<std::unique_ptr<Slot>> slots_;
  int current_ = 0;
  std::vector<std::unique_ptr<Layer>> layers_;
  TerminalPainter painter_;
  bool changed_ = true;      ///< The display is not the same as the state.
  bool blink_shown_ = true;
  Clock::time_point next_blink_{};
  bool finished_ = false;
};

}  // namespace openpcomm::dos
