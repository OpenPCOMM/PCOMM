// SPDX-License-Identifier: AGPL-3.0-only
// The path to the next node for LU 6.2: it carries complete messages of
// more than one session.
#pragma once

#include <memory>

#include "openpcomm/sna_link.h"
#include "openpcomm/sna_unit.h"

namespace openpcomm::sna {

/// Carries the messages between this node and the next one. A derived class
/// has the form of the messages on the network.
class Carrier : public LinkStatus {
 public:
  /// Start the connection.
  virtual void open() = 0;
  /// End the connection.
  virtual void close() = 0;
  /// Do the work that is possible now.
  /// @return The messages that arrived.
  virtual std::vector<Unit> poll() = 0;
  /// Send a message. The carrier learns from BIND and UNBIND which sessions
  /// exist.
  virtual void send(const Unit& unit) = 0;
  /// Return the address for a session that this side starts.
  virtual SessionAddress new_address() = 0;
  /// Return the longest request unit that needs no segments.
  virtual std::size_t maximum() const = 0;
  /// Return the number of the connection (transmission group), or zero.
  virtual int group() const { return 0; }
  /// Forget a session that ended.
  virtual void release(SessionAddress address) { static_cast<void>(address); }
};

/// Makes the addresses of the sessions between two nodes of type 2.1.
class AddressSource {
 public:
  /// @param own  True for the sessions that this node starts.
  explicit AddressSource(bool own = true) : own_(own) {}
  /// Return an address that no session has used for a long time.
  SessionAddress next();

 private:
  bool own_;
  int last_ = 0;
};

/// Carries the messages on a data link, with the header of a node of type
/// 2.1 (FID2).
class FrameCarrier : public Carrier {
 public:
  /// @param link  The data link.
  explicit FrameCarrier(std::unique_ptr<DataLink> link) : link_(std::move(link)) {}

  void open() override;
  void close() override;
  std::vector<Unit> poll() override;
  void send(const Unit& unit) override;
  SessionAddress new_address() override { return addresses_.next(); }
  std::size_t maximum() const override;
  int group() const override { return link_->group(); }
  void set_window(void* window, unsigned message) override { link_->set_window(window, message); }

 private:
  std::unique_ptr<DataLink> link_;
  PathControl2 path_;
  AddressSource addresses_;
};

}  // namespace openpcomm::sna
