// SPDX-License-Identifier: AGPL-3.0-only
// One session, as the page uses it.
#pragma once

#include <emscripten/val.h>

#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/connection.h"
#include "openpcomm/profile.h"
#include "web_link.h"

namespace openpcomm {

/// A session and its connection to a gateway, with simple types for
/// JavaScript.
class WebSession {
 public:
  /// @param profile  The text of a `.ws` file.
  /// @param socket   The WebSocket object. Refer to WebLink.
  WebSession(const std::string& profile, emscripten::val socket);

  void connect() { connection_.connect(); }
  void disconnect() { connection_.disconnect(); }
  /// Move the data that is ready. Call it after each event and one time
  /// each second.
  /// @return True if the session changed.
  bool run() { return connection_.run(Connection::Clock::now()); }

  // The events of the WebSocket.
  void on_open() { link_->on_open(); }
  void on_data(const std::string& data) { link_->on_data(data); }
  void on_close(const std::string& error) { link_->on_close(error); }

  /// Press a key.
  /// @param name  The name in the type Key, for example Pf3.
  /// @return False if there is no key with this name.
  bool key(const std::string& name);
  /// Type one character.
  void type(std::uint32_t character) { session().type(character); }
  /// Use a mouse button.
  /// @param button    0 left, 1 middle, 2 right, as in a browser event.
  /// @param action    0 press, 1 release, 2 double click.
  /// @param shift     True if the Shift key is down.
  /// @param position  The position on the screen, from 0.
  void mouse(int button, int action, bool shift, int position);
  void set_password(const std::string& password) { session().set_password(password); }

  int rows() const { return session().screen().rows(); }
  int columns() const { return session().screen().columns(); }
  int cursor() const { return session().screen().shown(session().screen().cursor()); }
  bool take_alarm() { return session().take_alarm(); }
  /// Take a new picture of the screen.
  /// @return A list with the numbers of the rows that changed.
  emscripten::val update();
  /// Return the last picture. Each cell has five numbers: the character,
  /// the look, the foreground color, the background color and the number of
  /// its graphics, which is 0 if it has none. The bits of the look are
  /// reverse, underline, blink, intense, separator, bold, italic and wide,
  /// from the lowest bit. A wide character also uses the next cell. The view is correct until the next call of a function
  /// in this class.
  emscripten::val cells() const;
  /// Return the graphics of cells side by side. Each cell must have some.
  /// @param position  The position of the first cell.
  /// @param count     The number of cells.
  /// @return An object with columns, rows and pixels. A pixel is a color as
  ///         in cells(), 0x2000000 for the color of the character, or
  ///         0x2000001 for the background.
  emscripten::val graphics(int position, int count) const;
  /// Return the state of the connection and of the keyboard.
  emscripten::val info() const;

 private:
  Session& session() { return connection_.session(); }
  const Session& session() const { return connection_.session(); }

  WebSession(const Profile& profile, WebLink* link);

  WebLink* link_;  ///< The connection owns it.
  Connection connection_;
  ScreenImage image_;
  std::vector<std::uint32_t> cells_;
};

}  // namespace openpcomm
