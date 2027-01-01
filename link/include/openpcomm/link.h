// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each connection type.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace openpcomm {

/// The condition of a connection.
enum class LinkState {
  Closed,      ///< No connection. Call open() to start one.
  Connecting,  ///< The link looks for the host or waits for its answer.
  Open,        ///< The link can send and receive.
  Failed,      ///< The connection ended with an error. Refer to error().
};

/// The condition of a connection and the text of its last error. It is the
/// part that is the same for the connections that carry bytes and the ones
/// that carry frames.
class LinkStatus {
 public:
  virtual ~LinkStatus() = default;
  LinkStatus() = default;
  LinkStatus(const LinkStatus&) = delete;
  LinkStatus& operator=(const LinkStatus&) = delete;

  /// Ask for a window message when the network has news. The owner then
  /// calls poll(). A link without this function does nothing, thus the
  /// owner must also use a timer.
  /// @param window   The HWND.
  /// @param message  The number of the message.
  virtual void set_window(void* window, unsigned message) {
    static_cast<void>(window);
    static_cast<void>(message);
  }

  /// Return the condition of the connection.
  LinkState state() const { return state_; }
  /// Return the text of the last error, for the user.
  const std::string& error() const { return error_; }

 protected:
  /// Set the condition of the connection.
  /// @param state  The new condition.
  /// @param error  The cause, if the new condition is Failed.
  void set_state(LinkState state, std::string error = {}) {
    state_ = state;
    error_ = std::move(error);
  }

 private:
  LinkState state_ = LinkState::Closed;
  std::string error_;
};

/// A connection that sends and receives bytes. Each connection type
/// inherits from this class. No function waits for the host.
class Link : public LinkStatus {
 public:
  /// Start the connection.
  virtual void open() = 0;
  /// End the connection. The unsent data is lost.
  virtual void close() = 0;
  /// Do the work that is possible now: connect, send and receive.
  /// @return The data that arrived. It is empty if there is none.
  virtual std::vector<std::uint8_t> poll() = 0;
  /// Put data in the send queue. poll() sends the data that remains.
  /// @param data  The bytes to send.
  virtual void send(std::span<const std::uint8_t> data) = 0;
  /// Return the number of bytes that the network did not accept yet.
  virtual std::size_t unsent() const { return 0; }
  /// Tell the host that no more data comes, after the data in the queue. The
  /// link can receive until the host closes the connection.
  virtual void finish() {}
  /// Return true if the host closed the connection, and no error occurred.
  /// The state is then also Failed.
  virtual bool ended() const { return false; }
  /// Make a link to a different port of the computer that this link is open
  /// to. A name can have more than one address, and this function uses the
  /// same one. The new link has no TLS.
  /// @return nullptr if the link does not know the address.
  virtual std::unique_ptr<Link> other_port(int) const { return nullptr; }

  /// Return false if a new try would have the same error.
  virtual bool can_retry() const { return true; }
};

}  // namespace openpcomm
