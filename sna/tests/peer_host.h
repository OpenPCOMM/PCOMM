// SPDX-License-Identifier: AGPL-3.0-only
// A node of type 2.1 for the tests of LU 6.2.
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "openpcomm/sna_peer_node.h"
#include "sna_host.h"

namespace test {

/// Keeps the news of a node and its conversations.
struct PeerLog : sna::PeerNodeUser, sna::Program {
  sna::Program* on_attach(sna::PeerSession&, ByteView name) override {
    news.push_back("attach " + words(Bytes(name.begin(), name.end())));
    return refuse ? nullptr : this;
  }
  void on_session_end(const sna::PeerSession*, const std::string& mode, std::uint32_t cause) override {
    news.push_back("session " + mode + " " + std::to_string(cause));
  }
  void on_other_unit(const sna::Unit& unit) override { news.push_back("other " + words(unit.data)); }
  void on_limits(int count) override { news.push_back("limits " + std::to_string(count)); }
  void on_record(sna::PeerSession&, int id, ByteView data) override {
    news.push_back("record " + std::to_string(id) + " " + words(Bytes(data.begin(), data.end())));
  }
  void on_turn(sna::PeerSession&) override { news.push_back("turn"); }
  void on_end(sna::PeerSession&, std::uint32_t cause) override { news.push_back("end " + std::to_string(cause)); }

  /// Return the oldest news.
  std::string next() {
    if (news.empty()) {
      return "";
    }
    std::string out = std::move(news.front());
    news.pop_front();
    return out;
  }

  std::deque<std::string> news;
  bool refuse = false;
};

/// A node on a link of the tests.
struct PeerTest {
  explicit PeerTest(bool adaptive = false) {
    auto memory = std::make_unique<MemoryLink>();
    link = memory.get();
    link->longest = 1033;
    node = std::make_unique<sna::PeerNode>(std::make_unique<sna::FrameCarrier>(std::move(memory)),
                                           sna::PeerNode::Options{"NET.PC", "NET.HOST", adaptive, 1024, false}, log);
    node->open();
    node->run();
  }
  /// Send a message of the host.
  void receive(const std::string& text) {
    link->input.push_back(bytes(text));
    node->run();
  }
  /// Check the next message of the node.
  void expect(const std::string& text) {
    const std::string next = link->output.empty() ? "" : words(link->output.front());
    if (!link->output.empty()) {
      link->output.pop_front();
    }
    CHECK_EQ(next, text.empty() ? "" : words(bytes(text)));
  }
  /// Start a session of this side with the response of a host.
  /// @param mode     The name of the properties.
  /// @param message  The first message.
  void start(const std::string& mode, sna::PeerSession::Message message) {
    node->send(mode, std::move(message));
    const Bytes request = std::exchange(link->output, {}).front();
    // The host answers with the values of the request and a window of two.
    sna::Unit unit;
    unit.decode(ByteView(request).subspan(6));
    sna::PeerBind bind = *sna::PeerBind::decode(unit.data);
    if (!bind.adaptive) {
      bind.primary_window = bind.secondary_window = 2;
    }
    Bytes answer{0x2f, 0x00, 0x01, 0x01, 0x00, 0x01, 0xeb, 0x80, 0x00};
    append(answer, bind.encode_response(unit.data));
    link->input.push_back(answer);
    node->run();
  }

  PeerLog log;
  MemoryLink* link;
  std::unique_ptr<sna::PeerNode> node;
};

/// A session of the program on a node that uses LU 6.2.
struct SessionTest {
  /// Return the path to the host of the test.
  std::unique_ptr<sna::Carrier> make_carrier() {
    auto memory = std::make_unique<MemoryLink>();
    link = memory.get();
    link->longest = 1033;
    return std::make_unique<sna::FrameCarrier>(std::move(memory));
  }
  /// Start the session.
  /// @param path     The link of the node.
  /// @param type     The type of the node.
  /// @param unit     The address of the unit in the node.
  /// @param session  The session.
  void connect(std::unique_ptr<sna::DataLink> path, sna::NodeType type, int unit, std::unique_ptr<Session> session) {
    node = std::make_shared<sna::Node>(std::move(path), type);
    connection = std::make_unique<Connection>(std::make_unique<sna::SnaLink>(node, static_cast<std::uint8_t>(unit)),
                                              std::move(session), false);
    connection->connect();
    run();
  }
  void run() {
    for (int i = 0; i < 6; ++i) {
      connection->run(Connection::Clock::now());
    }
  }
  void receive(const std::string& text) {
    link->input.push_back(bytes(text));
    run();
  }
  /// Return the next message, without the transmission header.
  Bytes next() {
    if (link->output.empty()) {
      return {};
    }
    Bytes out = std::move(link->output.front());
    link->output.pop_front();
    return Bytes(out.begin() + 6, out.end());
  }
  void expect(const std::string& text) { CHECK_EQ(words(next()), words(bytes(text))); }
  /// Accept the BIND of the node.
  /// @param address  The address of the session.
  /// @return The BIND.
  sna::PeerBind accept(const std::string& address) {
    sna::Unit unit;
    unit.decode(next());
    sna::PeerBind out = *sna::PeerBind::decode(unit.data);
    receive("2F 00 " + address + " 00 01 EB 80 00 " + words(out.encode_response(unit.data)));
    return out;
  }

  MemoryLink* link = nullptr;
  std::shared_ptr<sna::Node> node;
  std::unique_ptr<Connection> connection;
};

}  // namespace test
