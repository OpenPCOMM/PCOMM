// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_carrier.h"

namespace openpcomm::sna {

SessionAddress AddressSource::next() {
  // This node is the secondary station, and sets the indicator for its own
  // sessions. The two bytes of the address are not zero.
  constexpr int kNumbers = 254;
  const int number = last_++ % (kNumbers * kNumbers);
  return {static_cast<std::uint8_t>(number % kNumbers + 1), static_cast<std::uint8_t>(number / kNumbers + 1), own_};
}

void FrameCarrier::open() {
  path_.reset();
  link_->open();
  set_state(link_->state(), link_->error());
}

void FrameCarrier::close() {
  link_->close();
  set_state(LinkState::Closed);
}

std::vector<Unit> FrameCarrier::poll() {
  std::vector<Unit> out;
  for (const Bytes& part : link_->poll()) {
    if (auto received = path_.join(part); received.unit) {
      out.push_back(std::move(*received.unit));
    }
  }
  set_state(link_->state(), link_->error());
  return out;
}

void FrameCarrier::send(const Unit& unit) {
  for (Bytes& part : path_.split(unit, link_->maximum())) {
    link_->send(std::move(part));
  }
}

std::size_t FrameCarrier::maximum() const {
  constexpr std::size_t kHeaders = 9;
  return link_->maximum() - kHeaders;
}

}  // namespace openpcomm::sna
