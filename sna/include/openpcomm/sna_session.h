// SPDX-License-Identifier: AGPL-3.0-only
// The secondary half of a session with a host application: brackets,
// chains, pacing, the direction and the responses.
// Refer to the public manuals GA27-3136, "SNA Formats", and GC20-1868,
// "SNA: Sessions Between Logical Units".
#pragma once

#include <deque>

#include "openpcomm/sna_unit.h"

namespace openpcomm::sna {

/// The types of a logical unit (LU) that OpenPCOMM can be.
enum class LuType : std::uint8_t {
  CharacterPrinter = 1,  ///< LU 1: a printer with the SNA character string.
  Display = 2,           ///< LU 2: a 3270 display.
  DataStreamPrinter = 3, ///< LU 3: a printer with the 3270 data stream.
  Printer5250 = 4,       ///< LU 4: a 5250 printer.
  Display5250 = 7,       ///< LU 7: a 5250 display.
};

/// The session parameters that the program uses from a BIND.
class BindParameters {
 public:
  /// Read a BIND.
  /// @param request  The request unit, from its code X'31'.
  /// @return The cause of an error, or kNoSense.
  std::uint32_t read(ByteView request);

  LuType type = LuType::Display;
  /// True for FM and TS profile 7 of the 5250 devices. The data can start
  /// immediately after the BIND, and the requests have no numbers.
  bool simple_flow = false;
  bool negotiable = false;       ///< The answer must have the parameters.
  bool extended = false;         ///< There are control vectors, also in the answer.
  bool definite = false;         ///< This side must ask for a response to each chain.
  bool exception = false;        ///< This side asks for a response to an error.
  bool multiple_chains = false;  ///< This side can send a chain of more than one element.
  bool brackets = false;
  bool flip_flop = false;        ///< The two sides take turns.
  bool first_speaker = false;    ///< This side wins if the two sides start at the same time.
  bool sends_first = false;      ///< This side sends first if there are no brackets.
  int send_window = 0;           ///< The number of requests before a pacing response. Zero is no limit.
  std::size_t send_size = 0;     ///< The longest request unit of this side. Zero is no limit.

  /// Return the data of the positive response.
  /// @param request  The BIND.
  Bytes answer(ByteView request) const;

  /// Return a size from the notation "mantissa and exponent" of a BIND.
  static std::size_t decode_size(std::uint8_t code);
};

/// A complete chain of data from the host application.
struct Chain {
  int id = 0;                   ///< The number for HalfSession::answer().
  Bytes data;
  bool wants_answer = false;    ///< The host waits for the response.
  bool permits_answer = false;  ///< The host accepts the response of an error.
  bool may_send = false;        ///< This side can send after the chain.
  bool end_bracket = false;     ///< The chain is the end of a unit of work, for example a print job.
};

/// The owner of a half-session gets its news.
class HalfSessionUser {
 public:
  virtual ~HalfSessionUser() = default;
  /// Send a message to the host.
  virtual void transmit(Unit unit) = 0;
  /// Use a chain. The owner must call answer() for each chain.
  virtual void on_chain(const Chain& chain) = 0;
  /// The host wants to start to send.
  /// @return False to refuse.
  virtual bool on_bid() = 0;
  /// Use a signal of the host.
  /// @param signal  The code and its extension.
  /// @return False if the half-session must do the usual work.
  virtual bool on_signal(std::uint32_t signal) = 0;
  /// The host did not accept the last data.
  /// @param sense  The cause.
  virtual void on_refused(std::uint32_t sense) = 0;
};

/// The secondary side of a session with a host application (FM and TS
/// profile 3, or 7 for the 5250 devices).
class HalfSession {
 public:
  /// The signal of a partner that wants to send.
  static constexpr std::uint32_t kWantsTurn = 0x00010000;

  /// @param address     The session.
  /// @param parameters  The parameters of the BIND.
  /// @param user        The owner. It must live longer than this object.
  HalfSession(SessionAddress address, const BindParameters& parameters, HalfSessionUser& user);

  /// Use a message of the application. BIND and UNBIND are not for this class.
  void receive(const Unit& unit);
  /// Send a chain of data. It waits if the host did not give the direction.
  /// @param data  The data of the chain.
  void send(ByteView data);
  /// Send the response of a chain.
  /// @param id     The number of the chain. The chains before it are good.
  /// @param cause  The sense data of an error, or kNoSense.
  void answer(int id, std::uint32_t cause = kNoSense);
  /// Ask the host for its attention (SIGNAL).
  /// @param signal  The code and its extension.
  void signal(std::uint32_t signal = kWantsTurn);
  /// Ask the host to end the session, because the device does not operate.
  void request_shutdown();
  /// Tell the host the condition of this unit (LUSTAT).
  /// @param status  The status and its extension.
  void send_status(std::uint32_t status);

  /// Return true if this side can send now.
  bool may_send() const;
  /// Return the parameters of the session.
  const BindParameters& parameters() const { return parameters_; }

 private:
  enum class Direction : std::uint8_t { Contention, Send, Receive };
  /// A request that has no response yet.
  struct Pending {
    int id = 0;  ///< Zero for a request that needs no answer of the user.
    Unit request;
  };

  void reset_traffic();
  void on_session_control(const Unit& unit);
  void on_data_flow(const Unit& unit);
  void on_data(const Unit& unit);
  void on_response(const Unit& unit);
  std::uint32_t check_data(const Unit& unit) const;
  void complete_chain(const Unit& last);
  void respond(const Unit& request, std::uint32_t cause = kNoSense);
  void respond_in_order(const Unit& request);
  void flush_responses();
  void send_chain(ByteView data);
  void send_held();
  void send_expedited(Bytes data);
  void queue(Unit unit);
  void flush();

  SessionAddress address_;
  BindParameters parameters_;
  HalfSessionUser& user_;
  bool active_ = false;           ///< The host permitted the data traffic (SDT).
  bool in_bracket_ = false;
  bool bid_accepted_ = false;     ///< The host starts the next bracket.
  bool purge_ = false;            ///< The chain has an error. Ignore its other elements.
  bool in_chain_ = false;
  bool started_bracket_ = false;  ///< This side started the bracket, and the host sent no data after it.
  bool end_bracket_ = false;      ///< The chain that arrives ends the bracket.
  Direction direction_ = Direction::Contention;
  std::uint16_t receive_number_ = 0;
  std::uint16_t send_number_ = 0;
  std::uint16_t expedited_number_ = 0;
  Bytes chain_;
  int next_id_ = 1;
  std::deque<Pending> pending_;
  std::deque<Bytes> held_;        ///< The chains that wait for the direction.
  std::deque<Unit> output_;       ///< The requests that wait for pacing.
  int credit_ = 0;                ///< The number of requests that can go before a pacing response.
  int window_position_ = 0;       ///< The number of requests since the start of the window.
};

}  // namespace openpcomm::sna
