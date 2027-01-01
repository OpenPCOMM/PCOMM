// SPDX-License-Identifier: AGPL-3.0-only
// A host for the tests: it gives message parts to the node and keeps the
// answers.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "host_script.h"
#include "openpcomm/connection.h"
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
    if (std::exchange(wait, false)) {
      set_state(LinkState::Connecting);
    }
    return std::exchange(input, {});
  }
  void send(Bytes part) override { output.push_back(std::move(part)); }
  std::size_t maximum() const override { return longest; }

  std::vector<Bytes> input;
  std::deque<Bytes> output;
  std::size_t longest = 265;
  bool fail = false;
  bool wait = false;  ///< True to wait for the host again.
};

/// A node with a host of the tests.
struct SnaHost {
  /// @param type  The type of the node.
  explicit SnaHost(sna::NodeType type = sna::NodeType::Type2) {
    auto memory = std::make_unique<MemoryLink>();
    link = memory.get();
    node = std::make_shared<sna::Node>(std::move(memory), type);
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

/// A session of the program on a unit of the node.
struct SnaTerminal {
  /// @param host     The host.
  /// @param address  The address of the unit in the node.
  /// @param session  The session.
  SnaTerminal(SnaHost& host, std::uint8_t address, std::unique_ptr<Session> session)
      : host(host), connection(std::make_unique<sna::SnaLink>(host.node, address), std::move(session), false) {
    connection.connect();
    run();
  }
  /// Let the two sides work until there is no more data.
  void run() {
    for (int i = 0; i < 6; ++i) {
      connection.run(Connection::Clock::now());
    }
  }
  /// Send a message of the host and let the session use it.
  void receive(const std::string& text) {
    host.link->input.push_back(bytes(text));
    run();
  }
  /// Return the text of a row.
  std::string row(int number, std::size_t length) {
    return screen_text(connection.session().screen(), number, 1, length);
  }

  SnaHost& host;
  Connection connection;
};

}  // namespace test
