// SPDX-License-Identifier: AGPL-3.0-only
// A connection through a WebSocket of the browser.
#pragma once

#include <emscripten/val.h>

#include <string>
#include <vector>

#include "openpcomm/link.h"

namespace openpcomm {

/// A connection to a gateway. The page owns the WebSocket, because its
/// events arrive in JavaScript. This class gives orders to the page, and
/// the page reports the events.
class WebLink : public Link {
 public:
  /// @param socket  A JavaScript object with the functions open(), close()
  ///                and send(bytes).
  explicit WebLink(emscripten::val socket) : socket_(std::move(socket)) {}

  void open() override;
  void close() override;
  std::vector<std::uint8_t> poll() override;
  void send(std::span<const std::uint8_t> data) override;

  /// Learn that the gateway is connected to the host.
  void on_open() { set_state(LinkState::Open); }
  /// Learn that data arrived. The next poll() returns it.
  /// @param data  The bytes. They are in a string, because the JavaScript
  ///              binding copies a byte array into it in one step.
  void on_data(const std::string& data) { received_.insert(received_.end(), data.begin(), data.end()); }
  /// Learn that the connection ended.
  /// @param error  The cause, for the user.
  void on_close(const std::string& error) { set_state(LinkState::Failed, error); }

 private:
  emscripten::val socket_;
  std::vector<std::uint8_t> received_;
};

}  // namespace openpcomm
