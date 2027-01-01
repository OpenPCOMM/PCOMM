// SPDX-License-Identifier: AGPL-3.0-only
// The base class of the menus and dialogs, which show over the session.
#pragma once

#include <functional>
#include <optional>
#include <utility>

#include "console.h"

namespace openpcomm::dos {

/// A window over the session. The program gives each event to the top
/// layer. The session continues to get data from the host at the same time.
class Layer {
 public:
  using Action = std::function<void()>;

  virtual ~Layer() = default;
  Layer() = default;
  Layer(const Layer&) = delete;
  Layer& operator=(const Layer&) = delete;

  /// Draw the layer.
  /// @return The place of the text cursor, if the layer has one.
  virtual std::optional<Cursor> draw(Surface& surface) = 0;
  /// Use an event.
  virtual void handle(const Event& event) = 0;

  /// Return true after the user closed the layer.
  bool done() const { return done_; }
  /// Return the action to do after the program removed the layer. It can
  /// open a new layer.
  Action take_action() { return std::exchange(action_, nullptr); }

 protected:
  /// Close the layer.
  /// @param action  The function to do then.
  void close(Action action = nullptr) {
    done_ = true;
    action_ = std::move(action);
  }

  /// Return a rectangle in the center of the screen.
  static Rect center(const Surface& surface, int height, int width) {
    return {(surface.rows() - height) / 2, (surface.columns() - width) / 2, height, width};
  }

 private:
  bool done_ = false;
  Action action_;
};

}  // namespace openpcomm::dos
