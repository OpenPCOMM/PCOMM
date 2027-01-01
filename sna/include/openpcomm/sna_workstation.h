// SPDX-License-Identifier: AGPL-3.0-only
// 5250 devices on a network with LU 6.2: the node operates as an IBM 5494
// Remote Control Unit. One LU 6.2 session is for the controller, and the
// host starts one for each device. The sessions carry the usual messages of
// the 5250 devices.
// Refer to the public manual SC30-3533, "IBM 5494 Remote Control Unit
// Functions Reference", chapters 8, 10 and 13.
#pragma once

#include <map>
#include <memory>

#include "openpcomm/sna_link.h"
#include "openpcomm/sna_peer_node.h"

namespace openpcomm::sna {

/// Carries the messages of a node of type 1 in LU 6.2 sessions.
class WorkstationLink : public DataLink, private PeerNodeUser, private Program {
 public:
  /// The settings.
  struct Options {
    std::string name;     ///< The complete name of this node, for example NET.NAME.
    std::string partner;  ///< The complete name of the host.
    std::string mode = "QRMTWSC";  ///< The name of the session properties.
  };

  /// @param carrier  The path to the host.
  /// @param options  The settings.
  WorkstationLink(std::unique_ptr<Carrier> carrier, Options options);

  void open() override;
  void close() override;
  std::vector<Bytes> poll() override;
  void send(Bytes part) override;
  std::size_t maximum() const override;
  bool activates_node() const override { return false; }
  void on_unit(std::uint8_t address, bool on, bool printer) override;
  void set_window(void* window, unsigned message) override { node_.carrier().set_window(window, message); }

 private:
  Program* on_attach(PeerSession&, ByteView) override { return this; }
  void on_session_end(const PeerSession* session, const std::string& mode, std::uint32_t cause) override;
  void on_other_unit(const Unit& unit) override;
  void on_limits(int count) override;
  void on_record(PeerSession& session, int id, ByteView data) override;

  void on_controller_part(ByteView part);
  void send_controller(ByteView part);
  void send_products(std::uint8_t flags, int question, ByteView data);
  PeerSession::Message message(ByteView part) const;

  Options options_;
  PeerNode node_;
  bool asked_ = false;  ///< The host has the question for the number of sessions.
  /// The identifier of the records. The host can use a different one, and
  /// this side then uses it also.
  int record_id_ = 0x12a0;
  std::map<std::uint8_t, PeerSession*> devices_;  ///< The sessions, by the address of the device.
  std::map<std::uint8_t, bool> units_;            ///< The devices that are on. True is a printer.
  std::vector<Bytes> parts_;                      ///< The messages for the node.
};

}  // namespace openpcomm::sna
