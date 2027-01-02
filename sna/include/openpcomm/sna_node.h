// SPDX-License-Identifier: AGPL-3.0-only
// The SNA node of this computer: a physical unit (PU) of type 2.0 or 1 and
// its logical units (LUs). The control point of the host starts them.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/sna_link.h"
#include "openpcomm/sna_session.h"
#include "openpcomm/sna_unit.h"

namespace openpcomm::sna {

class Node;

/// The condition of a logical unit, for the status display.
struct LuStatus {
  std::uint8_t address = 0;
  bool active = false;         ///< The host activated it.
  bool in_use = false;         ///< A session of the user has it.
  bool bound = false;          ///< A host application uses it.
  LuType type = LuType::Display;  ///< The type of the session, if it is bound.
  Bytes application;           ///< The name of the host application, in EBCDIC.
};

/// A logical unit of the node. Each type of unit inherits from this class.
class LogicalUnit {
 public:
  /// @param address  The local address (1 to 254) that the host definition has.
  explicit LogicalUnit(std::uint8_t address) : address_(address) {}
  virtual ~LogicalUnit() = default;
  LogicalUnit(const LogicalUnit&) = delete;
  LogicalUnit& operator=(const LogicalUnit&) = delete;

  /// Return the local address.
  std::uint8_t address() const { return address_; }
  /// Use a message for this unit.
  virtual void receive(const Unit& unit) = 0;
  /// Go to the state before the activation. The link or the node stopped.
  virtual void reset() = 0;
  /// Return the condition of the unit.
  virtual LuStatus status() const = 0;

 protected:
  /// Send a message. It is lost if the node has no connection.
  void send_unit(Unit unit);
  /// Return the link of the node if the node is active, or nullptr.
  DataLink* link() const;

 private:
  friend class Node;
  std::uint8_t address_;
  Node* node_ = nullptr;
};

/// The user of a dependent unit gets the data of its sessions.
class LuUser {
 public:
  virtual ~LuUser() = default;
  /// Return true if the user can have a session of this type.
  virtual bool accepts(LuType type) const = 0;
  /// Return true if the user is a printer.
  virtual bool is_printer() const = 0;
  /// Learn that the host activated or deactivated the unit.
  virtual void on_active(bool active) = 0;
  /// Show text of the control point.
  virtual void on_control_text(ByteView text) = 0;
  /// Learn that an application started a session.
  /// @param request  The BIND.
  virtual void on_bind(ByteView request) = 0;
  /// Learn that the session with the application ended.
  /// @param type  The type from the UNBIND.
  virtual void on_unbind(std::uint8_t type) = 0;
  /// Use a chain of data. The user must call DependentLu::answer().
  virtual void on_chain(const Chain& chain) = 0;
  /// The application wants to start to send.
  virtual bool on_bid() = 0;
  /// Use a signal of the application.
  /// @return False if the unit must do the usual work.
  virtual bool on_signal(std::uint32_t signal) {
    static_cast<void>(signal);
    return false;
  }
  /// The application did not accept the last data.
  virtual void on_refused(std::uint32_t sense) = 0;
};

/// A logical unit that the control point of the host controls. This class is
/// for the 3270 devices: LU 1, 2 or 3.
class DependentLu : public LogicalUnit, private HalfSessionUser {
 public:
  using LogicalUnit::LogicalUnit;

  /// Connect a user to the unit, or disconnect it. The host learns that the
  /// unit is on or off.
  /// @param user  The user, or nullptr. It must live until the next call.
  void set_user(LuUser* user);
  /// Return true if the unit has a user.
  bool has_user() const { return user_ != nullptr; }

  /// Send text to the control point.
  void send_control_text(ByteView text);
  /// Send a network service to the control point.
  /// @param code  The three bytes that start the request.
  /// @param data  The other bytes.
  void send_service(std::uint32_t code, ByteView data);
  /// Return the user, or nullptr.
  const LuUser* user() const { return user_; }
  /// Tell the link that the unit is on or off.
  void tell_link();
  /// Return the session with the application, or nullptr.
  HalfSession* session() { return session_ ? &*session_ : nullptr; }
  /// Keep the application away while the user works with the control point.
  /// @param hold  True to refuse the data of the application.
  void hold_application(bool hold);
  /// Return true if the user works with the control point.
  bool application_held() const { return held_; }

  void receive(const Unit& unit) override;
  void reset() override;
  LuStatus status() const override;

 protected:
  /// Return the data after the types in the answer to the activation.
  virtual Bytes capabilities() const;
  /// Tell the host that the unit is on or off now.
  virtual void notify();
  /// Return the cause to refuse an application, if the unit has no user.
  virtual std::uint32_t no_user_cause() const { return kDisconnectedWillNotify; }
  /// Return the cause to refuse text of the control point, or kNoSense.
  virtual std::uint32_t text_cause() const;

  /// Send a request on the session with the control point.
  /// @param category   The category.
  /// @param data       The request.
  /// @param formatted  False for text.
  void send_control(Category category, Bytes data, bool formatted);

 private:
  void transmit(Unit unit) override { send_unit(std::move(unit)); }
  void on_chain(const Chain& chain) override;
  bool on_bid() override;
  bool on_signal(std::uint32_t signal) override { return has_user() && user_->on_signal(signal); }
  void on_refused(std::uint32_t sense) override;

  void on_control_session(const Unit& unit);
  void on_service(const Unit& unit);
  void on_bind(const Unit& unit);
  void end_session(std::uint8_t type);
  void answer(const Unit& request, std::uint32_t cause = kNoSense);

  LuUser* user_ = nullptr;
  bool active_ = false;
  bool held_ = false;              ///< The user works with the control point.
  bool refused_while_held_ = false;
  std::uint16_t control_number_ = 0;
  SessionAddress session_address_;
  Bytes application_;
  std::optional<HalfSession> session_;
};

/// A unit for a 5250 device: LU 4 or 7. Refer to the public manual
/// SA21-9247, "IBM 5250 Information Display System Functions Reference".
class DependentLu5250 : public DependentLu {
 public:
  using DependentLu::DependentLu;

 protected:
  Bytes capabilities() const override;
  void notify() override;
  std::uint32_t no_user_cause() const override { return kUnavailableResource; }
  std::uint32_t text_cause() const override { return has_user() ? kNoSense : kUnavailableResource; }
};

/// The node: one link to the host and the units that share it.
class Node {
 public:
  /// The state of the node, for the status display.
  struct Status {
    LinkState link = LinkState::Closed;
    std::string error;
    bool active = false;  ///< The host activated the node.
    std::vector<LuStatus> units;
  };
  /// Gets each part of a message.
  /// @param sent  True if this side sent it.
  using Trace = std::function<void(bool sent, ByteView part)>;

  /// @param link  The connection to the host.
  /// @param type  The type of the node.
  explicit Node(std::unique_ptr<DataLink> link, NodeType type = NodeType::Type2);
  ~Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  /// Start the connection, if there is none.
  void open();
  /// End the connection.
  void close();
  /// Do the work that is possible now.
  void run();
  /// Return the dependent unit with this address. The node makes it if it
  /// does not exist. In a node of type 1, the address of the first unit is
  /// PathControl3::kFirstUnit.
  DependentLu& unit(std::uint8_t address);

  /// Return the type of the node.
  NodeType type() const { return type_; }
  /// Return the connection to the host.
  DataLink& link() { return *link_; }
  /// Return true if a session uses one of the units.
  bool in_use() const;
  /// Return true if the host activated the node.
  bool active() const { return active_; }
  /// Return the state of the node and its units.
  Status status() const;
  /// Set the function that gets the trace.
  void set_trace(Trace trace) { trace_ = std::move(trace); }

 private:
  friend class LogicalUnit;
  void send(const Unit& unit);
  void receive(const Unit& unit);
  void on_physical_unit(const Unit& unit);
  void refuse(const Unit& unit, std::uint32_t cause);
  void reset();

  std::unique_ptr<DataLink> link_;
  NodeType type_;
  std::unique_ptr<PathControl> path_;
  std::map<std::uint8_t, std::unique_ptr<DependentLu>> units_;
  bool active_ = false;
  Trace trace_;
};

}  // namespace openpcomm::sna
