// SPDX-License-Identifier: AGPL-3.0-only
// The connection between an SNA unit and a session of the program.
#pragma once

#include <deque>
#include <memory>
#include <string>
#include <utility>

#include "openpcomm/link.h"
#include "openpcomm/sna_node.h"
#include "openpcomm/telnet.h"
#include "openpcomm/tn3270e.h"
#include "openpcomm/tn5250e.h"

namespace openpcomm::sna {

/// Shows a dependent unit as a Telnet host. Thus the sessions for displays
/// and printers need no changes for SNA. A derived class has the protocol of
/// one type of terminal.
class Gateway : public Telnet, protected LuUser {
 public:
  ~Gateway() override;

  /// Start the negotiation with the session.
  virtual void start();
  /// Disconnect the session from the unit.
  void stop();
  /// Do the work that no message started. The link calls this function each
  /// time before it gives data to the session.
  virtual void update() = 0;

 protected:
  /// @param unit  The unit. It must live longer than this object.
  explicit Gateway(DependentLu& unit) : unit_(unit) {}

  /// Connect the session to the unit.
  void connect() { unit_.set_user(this); }
  /// Use a complete record of the session.
  virtual void on_record(ByteView record) = 0;
  /// Return the name of the unit for the status line, for example LU002.
  std::string unit_name() const;

  bool accept_local(std::uint8_t opt) const override;
  bool accept_remote(std::uint8_t opt) const override { return Gateway::accept_local(opt); }
  bool is_printer() const override { return printer_; }
  void on_active(bool) override {}

  DependentLu& unit_;
  bool printer_ = false;
  std::deque<int> open_;  ///< The chains that the session did not answer.

 private:
  void on_data(ByteView data) override { append(record_, data); }
  void on_record_end() override { on_record(std::exchange(record_, {})); }
  std::string next_terminal_type() override { return {}; }

  Bytes record_;
};

/// The TN3270E host (RFC 2355) for the units 1, 2 and 3. This protocol is
/// made to carry the sessions of these units.
class Gateway3270 : public Gateway {
 public:
  explicit Gateway3270(DependentLu& unit) : Gateway(unit) {}

  void start() override;
  void update() override;

 private:
  using Functions = Tn3270e::Functions;

  bool accept_remote(std::uint8_t opt) const override;
  void on_record(ByteView record) override;
  void on_command(std::uint8_t command) override;
  void on_option_changed(std::uint8_t opt) override;
  void on_subnegotiation(std::uint8_t opt, ByteView data) override;

  bool accepts(LuType type) const override;
  void on_control_text(ByteView text) override;
  void on_bind(ByteView request) override;
  void on_unbind(std::uint8_t type) override;
  void on_chain(const Chain& chain) override;
  bool on_bid() override;
  void on_refused(std::uint32_t) override { may_send_ = false; }
  void on_active(bool active) override;

  void on_response(ByteView record);
  void offer_control_point();
  void send_typed(std::uint8_t type, std::uint8_t request, std::uint8_t response, int sequence, ByteView data);

  Functions functions_;
  bool may_send_ = true;  ///< The session knows that it can send.
};

/// The TN5250E host (RFC 1205 and RFC 4777) for the units 4 and 7.
class Gateway5250 : public Gateway {
 public:
  explicit Gateway5250(DependentLu& unit) : Gateway(unit) {}

  void start() override;
  void update() override;

 private:
  void on_record(ByteView record) override;
  void on_option_changed(std::uint8_t opt) override;
  void on_subnegotiation(std::uint8_t opt, ByteView data) override;

  bool accepts(LuType type) const override;
  void on_control_text(ByteView text) override;
  void on_bind(ByteView request) override;
  void on_unbind(std::uint8_t type) override;
  void on_chain(const Chain& chain) override;
  bool on_bid() override { return true; }
  bool on_signal(std::uint32_t signal) override;
  void on_refused(std::uint32_t) override {}

  void answer_given(std::uint32_t cause = kNoSense);
  void send_startup();
  void send_typed(int type, Opcode5250 opcode, ByteView data);
  void send_display(Opcode5250 opcode, ByteView data = {}) { send_typed(0, opcode, data); }

  int given_ = 0;  ///< The last chain that the session has, or zero.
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
  void release();

  std::shared_ptr<Node> node_;
  DependentLu& unit_;
  std::unique_ptr<Gateway> gateway_;
};

}  // namespace openpcomm::sna
