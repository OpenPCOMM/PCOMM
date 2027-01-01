// SPDX-License-Identifier: AGPL-3.0-only
#include "web_link.h"

#include <utility>

namespace openpcomm {

void WebLink::open() {
  received_.clear();
  set_state(LinkState::Connecting);
  socket_.call<void>("open");
}

void WebLink::close() {
  received_.clear();
  set_state(LinkState::Closed);
  socket_.call<void>("close");
}

std::vector<std::uint8_t> WebLink::poll() { return std::exchange(received_, {}); }

void WebLink::send(std::span<const std::uint8_t> data) {
  // The page must copy the bytes before it returns.
  socket_.call<void>("send", emscripten::val(emscripten::typed_memory_view(data.size(), data.data())));
}

}  // namespace openpcomm
