// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/link.h"

#include "test.h"

namespace {

/// A link that gives back the data that it gets.
class EchoLink : public openpcomm::Link {
 public:
  void open() override { set_state(openpcomm::LinkState::Open); }
  void close() override { set_state(openpcomm::LinkState::Closed); }
  std::vector<std::uint8_t> poll() override { return std::move(data_); }
  void send(std::span<const std::uint8_t> data) override { data_.assign(data.begin(), data.end()); }

 private:
  std::vector<std::uint8_t> data_;
};

}  // namespace

TEST(link_starts_closed_and_opens) {
  EchoLink link;
  CHECK(link.state() == openpcomm::LinkState::Closed);
  link.open();
  CHECK(link.state() == openpcomm::LinkState::Open);
}
