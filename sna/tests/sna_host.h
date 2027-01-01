// SPDX-License-Identifier: AGPL-3.0-only
// A host for the tests: it gives message parts to the node and keeps the
// answers.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "host_script.h"
#include "openpcomm/sna_gateway.h"
#include "openpcomm/sna_node.h"
#include "test.h"

namespace test {

using namespace openpcomm;

/// A link without a network.
class MemoryLink : public sna::DataLink {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  std::vector<Bytes> poll() override {
    if (fail) {
      set_state(LinkState::Failed, "The test stopped the link.");
    }
    return std::exchange(input, {});
  }
  void send(Bytes part) override { output.push_back(std::move(part)); }
  std::size_t maximum() const override { return longest; }

  std::vector<Bytes> input;
  std::deque<Bytes> output;
  std::size_t longest = 265;
  bool fail = false;
};

/// A node with a host of the tests.
struct SnaHost {
  SnaHost() {
    auto memory = std::make_unique<MemoryLink>();
    link = memory.get();
    node = std::make_shared<sna::Node>(std::move(memory));
  }

  /// Send a part of a message and let the node work.
  /// @param text  The bytes in the notation of the scripts.
  void send(const std::string& text) {
    link->input.push_back(bytes(text));
    node->run();
  }
  /// Return the next part from the node in the notation of the scripts.
  std::string next() {
    if (link->output.empty()) {
      return "";
    }
    const Bytes part = std::move(link->output.front());
    link->output.pop_front();
    return words(part);
  }
  /// Activate the node and the unit 2.
  void activate() {
    send("2D 00 00 00 00 01  6B 80 00  11 01 01");
    send("2D 00 02 00 00 01  6B 80 00  0D 01 01");
    link->output.clear();
  }

  MemoryLink* link;
  std::shared_ptr<sna::Node> node;
};

}  // namespace test
