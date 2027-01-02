// SPDX-License-Identifier: AGPL-3.0-only
// SNA on a local network: the connections of IEEE 802.2 (LLC type 2) on
// Ethernet. Refer to the public manuals GA27-3136, "SNA Formats", chapter 1,
// and SC30-3374, "Token-Ring Network Architecture Reference", chapters 11
// to 13.
#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "openpcomm/sna_link.h"
#include "openpcomm/sna_window.h"

namespace openpcomm::sna {

/// The address of an adapter, in the form of Ethernet.
using MacAddress = std::array<std::uint8_t, 6>;

/// Read an address, for example 02:00:00:00:00:01 or 400000000001.
/// @return Nothing if the text is not correct.
std::optional<MacAddress> read_mac_address(const std::string& text);
/// Return an address with colons between its bytes.
std::string to_text(const MacAddress& address);
/// Change an address between the form of Ethernet and the form of Token-Ring,
/// where the bits of each byte have the opposite order.
MacAddress reverse_bits(MacAddress address);

/// An adapter that sends and receives complete Ethernet frames.
class FramePort : public LinkStatus {
 public:
  /// Start to use the adapter. The port is open or has an error after this.
  virtual void open() = 0;
  /// Release the adapter.
  virtual void close() = 0;
  /// Return the frames for this computer that arrived.
  virtual std::vector<Bytes> poll() = 0;
  /// Send a frame, from the destination address on.
  virtual void send(ByteView frame) = 0;
  /// Return the address of this side. It is correct when the port is open.
  virtual MacAddress address() const = 0;
};

/// A connection with a host on the same local network.
class LlcLink : public DataLink {
 public:
  using Clock = std::chrono::steady_clock;

  /// The settings of the connection.
  struct Options {
    MacAddress host{};                 ///< The address of the host, in the form of Ethernet.
    std::uint8_t host_service = 0x04;  ///< The service access point (SAP) of the host.
    std::uint8_t service = 0x04;       ///< The service access point of this side.
    NodeIdentity identity;
    std::size_t maximum = 1493;  ///< The longest part of a message.
    int window = 7;              ///< The number of frames without an answer (1 to 127).
    std::chrono::milliseconds reply_time{1000};       ///< The time to wait for an answer.
    std::chrono::milliseconds idle_time{30000};       ///< The time before a test of a quiet connection.
    int attempts = 10;           ///< The number of times to send a frame.
    std::function<Clock::time_point()> now = [] { return Clock::now(); };
  };

  /// @param port     The adapter.
  /// @param options  The settings.
  LlcLink(std::unique_ptr<FramePort> port, Options options);
  ~LlcLink() override { close(); }

  void open() override;
  void close() override;
  std::vector<Bytes> poll() override;
  void send(Bytes part) override;
  std::size_t maximum() const override { return options_.maximum; }
  int group() const override { return group_; }
  void set_window(void* window, unsigned message) override { port_->set_window(window, message); }

 private:
  /// The steps of a connection.
  enum class Step : std::uint8_t {
    Find,      ///< TEST asks if the host is on the network.
    Identify,  ///< XID tells the host who calls. Then the host connects.
    Connected,
  };
  /// A frame without the two addresses of the adapters.
  struct Frame {
    bool response = false;
    std::uint8_t service = 0;  ///< The service access point of this side.
    std::uint8_t control = 0;
    std::uint8_t count = 0;    ///< The second byte of the control field, or zero.
    ByteView data;
  };

  std::optional<Frame> read(ByteView bytes) const;
  void receive(const Frame& frame, std::vector<Bytes>& parts);
  void on_unnumbered(const Frame& frame);
  void on_numbered(const Frame& frame, std::vector<Bytes>& parts);
  void on_time(Clock::time_point now);
  void start(Step step);
  void ask();
  void connect();
  void fail(const std::string& error);
  void transmit();
  void send_supervisory(std::uint8_t control, bool response, bool flag);
  void send_frame(std::uint8_t service, bool response, ByteView control, ByteView data = {});
  void start_timer(std::chrono::milliseconds time) { deadline_ = options_.now() + time; }

  std::unique_ptr<FramePort> port_;
  Options options_;
  Step step_ = Step::Find;
  FrameWindow window_{128};
  int tries_ = 0;             ///< The number of frames without an answer.
  bool host_busy_ = false;
  bool checks_ = false;       ///< This side waits for the answer to a poll.
  bool rejected_ = false;     ///< This side asked for the missing frames.
  bool owes_answer_ = false;  ///< The host does not know that its frames arrived.
  Clock::time_point deadline_{};
  int group_ = 0;
};

}  // namespace openpcomm::sna
