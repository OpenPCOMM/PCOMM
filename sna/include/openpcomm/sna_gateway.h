// SPDX-License-Identifier: AGPL-3.0-only
// The connection between an SNA unit and a session of the program.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "openpcomm/link.h"
#include "openpcomm/sna_node.h"
#include "openpcomm/telnet.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm::sna {

/// Shows a dependent unit as a TN3270E host (RFC 2355). Thus the sessions
/// for displays and printers need no changes for SNA: TN3270E is made to
/// carry the sessions of these units.
class Gateway3270 : public Telnet, private LuUser {
 public:
  /// @param unit  The unit. It must live longer than this object.
  explicit Gateway3270(DependentLu& unit);
  ~Gateway3270() override;

  /// Start the negotiation with the session.
  void start();
  /// Disconnect the session from the unit.
  void stop();
  /// Tell the session if it can send now.
  void update();

 private:
  using Functions = Tn3270e::Functions;

  bool accept_local(std::uint8_t opt) const override;
  bool accept_remote(std::uint8_t opt) const override;
  void on_data(ByteView data) override { append(record_, data); }
  void on_record_end() override;
  void on_command(std::uint8_t command) override;
  void on_option_changed(std::uint8_t opt) override;
  void on_subnegotiation(std::uint8_t opt, ByteView data) override;
  std::string next_terminal_type() override { return {}; }

  bool accepts(LuType type) const override;
  void on_active(bool) override {}
  void on_control_text(ByteView text) override;
  void on_bind(ByteView request) override;
  void on_unbind(std::uint8_t type) override;
  void on_chain(const Chain& chain) override;
  bool on_bid() override;
  void on_refused(std::uint32_t) override { may_send_ = false; }

  void on_response(ByteView record);
  void send_typed(std::uint8_t type, std::uint8_t request, std::uint8_t response, int sequence, ByteView data);

  DependentLu& unit_;
  Bytes record_;
  Functions functions_;
  bool printer_ = false;
  bool may_send_ = true;     ///< The session knows that it can send.
  std::deque<int> open_;     ///< The chains that the session did not answer.
};

/// A connection of a session through a unit of the node.
class SnaLink : public Link {
 public:
  /// @param node     The node. More than one session can use it.
  /// @param address  The local address of the unit.
  SnaLink(std::shared_ptr<Node> node, std::uint8_t address);
  ~SnaLink() override;

  void open() override;
  void close() override;
  Bytes poll() override;
  void send(ByteView data) override;
  void set_window(void* window, unsigned message) override { node_->link().set_window(window, message); }

 private:
  std::shared_ptr<Node> node_;
  DependentLu& unit_;
  std::unique_ptr<Gateway3270> gateway_;
};

}  // namespace openpcomm::sna
