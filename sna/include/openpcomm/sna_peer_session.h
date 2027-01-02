// SPDX-License-Identifier: AGPL-3.0-only
// One half of a session between two programs (LU 6.2), and the
// conversation that uses it.
// Refer to the public manuals SC31-6808, "SNA LU 6.2 Reference: Peer
// Protocols", chapter 6, and GA27-3136-20, "SNA Formats", chapters 11 and 12.
#pragma once

#include <deque>

#include "openpcomm/sna_bind.h"
#include "openpcomm/sna_pacing.h"
#include "openpcomm/sna_unit.h"

namespace openpcomm::sna {

class PeerSession;

/// Return a record of the general data stream (GDS): its length, its
/// identifier and its data.
/// @param id    The identifier.
/// @param data  The data. It can have 32763 bytes.
Bytes make_record(int id, ByteView data);

/// One side of a conversation: a transaction program.
class Program {
 public:
  virtual ~Program() = default;
  /// Use a record of the partner.
  /// @param session  The session of the conversation.
  /// @param id       The identifier of the record.
  /// @param data     The data after the identifier.
  virtual void on_record(PeerSession& session, int id, ByteView data) = 0;
  /// The partner waits for data of this side.
  virtual void on_turn(PeerSession& session) { static_cast<void>(session); }
  /// The conversation ended.
  /// @param cause  The sense data of an error, or kNoSense.
  virtual void on_end(PeerSession& session, std::uint32_t cause) {
    static_cast<void>(session);
    static_cast<void>(cause);
  }
};

/// The owner of a session gets its news.
class PeerSessionUser {
 public:
  virtual ~PeerSessionUser() = default;
  /// Send a message to the partner.
  virtual void transmit(Unit unit) = 0;
  /// The partner starts a conversation.
  /// @param name  The name of the program that the partner wants.
  /// @return The program, or nullptr if there is none with this name.
  virtual Program* on_attach(PeerSession& session, ByteView name) = 0;
};

/// A half-session with FM profile 19 and TS profile 7.
class PeerSession {
 public:
  /// What occurs after the data of a message.
  enum class After : std::uint8_t {
    GiveTurn,  ///< The partner can send its answer.
    End,       ///< The conversation ends.
  };
  /// Records that go to the partner together.
  struct Message {
    Bytes program;  ///< The name of the program of the partner, for a new conversation.
    Bytes data;     ///< One or more records.
    After after = After::End;
    Program* sender = nullptr;  ///< The program of this side, or nullptr.
  };

  /// @param address     The session.
  /// @param parameters  The result of the BIND.
  /// @param primary     True if this side sent the BIND. It then starts.
  /// @param user        The owner. It must live longer than this object.
  PeerSession(SessionAddress address, PeerBind parameters, bool primary, PeerSessionUser& user);

  /// Put a message in the queue before begin().
  void add(Message message) { queue_.push_back(std::move(message)); }
  /// Start to send. The primary side calls this function one time.
  void begin();
  /// Send a message. It waits until this side can send. If a conversation is
  /// open, the message is a part of it.
  void send(Message message);
  /// Use a message of the partner. BIND and UNBIND are not for this class.
  void receive(const Unit& unit);
  /// Tell the program that the session ended.
  void stop(std::uint32_t cause);

  SessionAddress address() const { return address_; }
  const PeerBind& parameters() const { return parameters_; }
  /// Return true if this side wins when the two sides start at the same time.
  bool primary() const { return primary_; }
  /// Return true if the session has no conversation and no message that waits.
  bool idle() const { return phase_ == Phase::Between && queue_.empty() && !waits_; }

 private:
  enum class Phase : std::uint8_t { Between, Send, Receive };

  void on_response(const Unit& unit);
  void on_data_flow(const Unit& unit);
  void on_data(const Unit& unit);
  bool on_begin_bracket(const Unit& unit);
  void on_header(ByteView& data);
  void read_records();
  void on_chain_end(const Unit& last);
  void next();
  void send_chain(ByteView header, ByteView data, After after, bool begin);
  void send_status(After after);
  void send_bid_again();
  void finish(std::uint32_t cause);
  void respond(const Unit& request, std::uint32_t cause = kNoSense);
  void queue(Unit unit);
  void flush();

  SessionAddress address_;
  PeerBind parameters_;
  bool primary_;
  PeerSessionUser& user_;
  Pacer pacer_;
  std::size_t longest_;          ///< The longest request unit of this side.

  Phase phase_;                  ///< The session starts in a bracket of the primary side.
  bool attached_ = false;        ///< The bracket has a conversation.
  Program* program_ = nullptr;   ///< The program of this side in the conversation.
  std::uint32_t error_ = kNoSense;    ///< The error that the partner told.
  std::uint32_t refusal_ = kNoSense;  ///< The error of this side for the chain that arrives.
  bool purge_ = false;           ///< Ignore the other elements of the chain.
  bool in_chain_ = false;
  bool receives_ = false;        ///< This side uses a message now.
  bool waits_ = false;           ///< The bracket ends when the response arrives.
  bool stopped_ = false;         ///< The partner wants no more brackets.
  bool refused_ = false;         ///< The partner will tell when this side can start.
  bool signaled_ = false;
  std::optional<Message> bid_;   ///< The message that asked for the session.
  bool bid_lost_ = false;        ///< The partner started at the same time and wins.
  std::uint16_t send_number_ = 0;
  std::uint16_t bracket_;        ///< The identifier in the responses.
  Bytes input_;
  Bytes record_;
  std::deque<Message> queue_;
  std::deque<Unit> output_;      ///< The requests that wait for pacing.
};

}  // namespace openpcomm::sna
