// SPDX-License-Identifier: AGPL-3.0-only
// A transport connection of High-Performance Routing (RTP). It carries
// messages in their order and without loss on a path that can lose packets.
// Refer to the public manual GA27-3136-20, "SNA Formats", chapter 2, and to
// the public draft "APPN High Performance Routing" (1993), section 7.2.
#pragma once

#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/sna_rate.h"
#include "openpcomm/sna_rtp_packet.h"

namespace openpcomm::sna::rtp {

/// One side of a connection.
class Connection {
 public:
  struct Options {
    std::uint64_t id = 0;          ///< The identifier that this side selects.
    Endpoint source;               ///< This side.
    std::size_t maximum = 1400;    ///< The longest packet, without the network header.
    std::uint32_t capacity = 10000;  ///< The speed of the slowest link in Kbps.
    int attempts = 6;              ///< The number of questions without an answer.
  };
  /// A packet to send.
  struct Outgoing {
    Bytes data;
    bool urgent = false;  ///< The nodes of the path must not wait for more data.
  };

  /// Make a connection that this side starts with its first message.
  /// @param options    The settings.
  /// @param setup      The segment that starts it.
  /// @param switching  The segment that tells the path to this side.
  Connection(Options options, Segment setup, Segment switching);
  /// Make a connection that the other side started.
  /// @param options  The settings.
  /// @param first    The packet that starts it. Give it also to receive().
  Connection(Options options, const Packet& first);

  /// Start the connection without a message.
  void start() { must_start_ = starts_; }
  /// Put a message in the send queue.
  void send(ByteView message);
  /// Put a signal to the other user in the send queue.
  /// @param ends  True if this side sends nothing after it.
  void send(Signal signal, bool ends = false);
  /// Use a packet.
  /// @param slowdown  The warning in the header of the network layer.
  /// @return The complete messages.
  std::vector<Bytes> receive(const Packet& packet, Rate::Action slowdown, Clock::time_point now);
  /// Return the packets that can go now.
  std::vector<Outgoing> poll(Clock::time_point now);

  /// Return the last signal of the other user, and forget it.
  std::optional<Signal> take_signal() { return std::exchange(signal_, std::nullopt); }
  /// Return true if the other side does not answer, or told an error.
  bool failed() const { return failed_; }
  /// Return true if the connection ended correctly.
  bool ended() const { return ended_; }
  std::uint64_t id() const { return options_.id; }
  /// Return the time of a question and its answer.
  Microseconds round_trip() const { return round_trip_; }
  /// Return the speed in Kbps.
  std::uint32_t speed() const { return sender_.speed(); }

 private:
  /// A part of a message that the other side did not confirm.
  struct Block {
    std::uint32_t sequence = 0;
    Bytes data;
    bool first = false, last = false;
    bool held = false;   ///< The other side has it, but not all data before it.
    bool again = false;  ///< Send it again.
    Clock::time_point sent{};  ///< Zero if it was not sent.
    /// Return the number of the byte after this block. The end of a message
    /// also has a number.
    std::uint32_t end() const { return sequence + static_cast<std::uint32_t>(data.size()) + (last ? 1 : 0); }
  };
  /// A part of a message that arrived before the data in front of it.
  struct Early {
    Bytes data;
    bool first = false, last = false;
  };

  void accept(const Packet& packet, std::vector<Bytes>& messages, Clock::time_point now);
  void deliver(ByteView data, bool first, bool last, std::vector<Bytes>& messages);
  void on_status(const Status& status, Clock::time_point now);
  void on_rate(const Rate& rate, Clock::time_point now);
  Status status() const;
  Outgoing make_packet(Block* block, bool asks, Clock::time_point now);
  Block* next_block(Clock::time_point now);
  std::uint32_t unsent() const;
  Microseconds timer() const;

  Options options_;
  bool starts_ = false;     ///< This side sends the setup, and has no answer.
  bool must_start_ = false;  ///< Send the setup also if there is no message.
  bool confirms_ = false;   ///< The other side does not use the identifier of this side.
  std::uint64_t partner_ = 0;  ///< The identifier that the other side selected.
  std::vector<Segment> setup_;

  // The data to the other side.
  std::deque<Block> blocks_;
  std::uint32_t next_ = 0;   ///< The number for the next new byte.
  std::vector<Segment> signals_;  ///< They go in each question until an answer arrives.
  bool sends_end_ = false;
  bool signals_went_ = false;  ///< The last question had the signals.

  // The data from the other side.
  std::uint32_t expected_ = 0;
  std::map<std::uint32_t, Early> early_;  ///< The key is the number of the first byte.
  std::optional<std::uint32_t> empty_gap_;  ///< An empty packet told the number of missing bytes.
  std::optional<Clock::time_point> gap_since_;
  Bytes message_;
  bool owes_status_ = false;
  std::optional<Rate::Action> owes_rate_;

  // The questions for the status.
  std::uint16_t number_ = 0;        ///< The number of the last status of this side.
  std::uint16_t partner_number_ = 0;
  std::uint16_t question_ = 0;      ///< The number of the status in the last question.
  std::optional<Clock::time_point> asked_;  ///< The time of the question without an answer.
  int tries_ = 0;
  Microseconds round_trip_{0};

  RateSender sender_;
  RateReceiver receiver_;
  Clock::time_point measured_{};  ///< The time of the last question for the speed.
  std::optional<Signal> signal_;
  bool failed_ = false;
  bool ended_ = false;
};

}  // namespace openpcomm::sna::rtp
