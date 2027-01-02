// SPDX-License-Identifier: AGPL-3.0-only
// 3270 devices on an APPN network: the node is a dependent LU requester
// (DLUR). The messages of the control point of the host go in LU 6.2
// sessions, and the sessions of the applications go directly to this node.
// Refer to the public manual GA27-3136-20, "SNA Formats": the variable
// X'1500' and the control vectors X'46', X'51' and X'60'.
#pragma once

#include <map>
#include <memory>

#include "openpcomm/sna_link.h"
#include "openpcomm/sna_peer_node.h"

namespace openpcomm::sna {

/// The conversations between this control point and the one of the network
/// node. Each side tells the other one its functions.
class ControlPoint : public Program {
 public:
  /// Return true if a conversation is for this class.
  static bool is_program(ByteView name);
  /// Start the exchange.
  void start(PeerNode& node);
  /// Return true if the network node told its functions.
  bool ready() const { return ready_; }
  /// Forget the partner.
  void reset() { ready_ = false; }

 private:
  void on_record(PeerSession& session, int id, ByteView data) override;

  bool ready_ = false;
};

/// Carries the messages of a node of type 2 on an APPN network.
class DlurLink : public DataLink, private PeerNodeUser, private Program {
 public:
  /// The settings.
  struct Options {
    std::string name;    ///< The complete name of this node, for example NET.NAME.
    std::string server;  ///< The complete name of the control point of the host (DLUS).
    NodeIdentity identity;        ///< The numbers from the definition of the unit on the host.
    bool control_sessions = true;  ///< The path needs sessions between the control points.
  };

  /// @param carrier  The path to the host.
  /// @param options  The settings.
  DlurLink(std::unique_ptr<Carrier> carrier, Options options);

  void open() override;
  void close() override;
  std::vector<Bytes> poll() override;
  void send(Bytes part) override;
  std::size_t maximum() const override { return kNoLimit; }
  void set_window(void* window, unsigned message) override { node_.carrier().set_window(window, message); }

 private:
  /// The carrier makes the segments, if they are necessary.
  static constexpr std::size_t kNoLimit = 0x10000;
  /// A session of an application. The node uses one byte for the partner.
  struct Application {
    SessionAddress path;  ///< The address on the path.
    SessionAddress unit;  ///< The address in the node.
    std::optional<ProcedureId> procedure;
    bool ends = false;    ///< The next response ends the session.
  };

  Program* on_attach(PeerSession& session, ByteView name) override;
  void on_session_end(const PeerSession* session, const std::string& mode, std::uint32_t cause) override;
  void on_other_unit(const Unit& unit) override;
  void on_record(PeerSession& session, int id, ByteView data) override;

  void request_activation();
  void send_to_server(ByteView part, bool first);
  void start_application(const Unit& unit);
  void learn_name(const Unit& unit, ByteView vectors);
  void give(Unit unit, SessionAddress address);
  void end_application(std::vector<Application>::iterator item);

  Options options_;
  PeerNode node_;
  ControlPoint control_point_;
  PathControl2 path_;
  bool asked_control_ = false;
  bool asked_server_ = false;
  ProcedureId procedure_;                     ///< The identifier of the activation.
  std::map<std::string, std::uint8_t> names_;  ///< The addresses of the units.
  std::vector<Application> applications_;
  std::vector<Bytes> parts_;                  ///< The messages for the node.
};

}  // namespace openpcomm::sna
