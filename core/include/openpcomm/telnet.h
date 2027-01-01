// SPDX-License-Identifier: AGPL-3.0-only
// The Telnet protocol: commands, options and records (RFC 854, 855, 860,
// 885, 1091, 1143 and 1572).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The Telnet commands.
namespace tn {
inline constexpr std::uint8_t kEor = 239, kSe = 240, kNop = 241, kBreak = 243, kInterrupt = 244,
                              kAbortOutput = 245, kGoAhead = 249, kSb = 250, kWill = 251, kWont = 252,
                              kDo = 253, kDont = 254, kIac = 255;
}  // namespace tn

/// The Telnet options that the program knows.
namespace option {
inline constexpr std::uint8_t kBinary = 0, kEcho = 1, kSuppressGoAhead = 3, kTimingMark = 6,
                              kTerminalType = 24, kEndOfRecord = 25, kWindowSize = 31, kNewEnviron = 39,
                              kTn3270e = 40, kStartTls = 46;
}  // namespace option

/// One variable for the NEW-ENVIRON option.
struct EnvironmentVariable {
  std::string name;
  std::string value;
  bool user_defined = false;  ///< True for the USERVAR type.
  bool secret = false;        ///< True if the value must not be in a trace.
};

/// The client side of a Telnet connection. Bytes from the host go in, and
/// decoded data and answers come out. The class does no input or output.
///
/// A derived class selects the options and uses the data. The state of an
/// option changes only one time for each request, thus two programs cannot
/// send the same option to each other without an end (RFC 1143).
class Telnet {
 public:
  Telnet() = default;
  virtual ~Telnet() = default;
  Telnet(const Telnet&) = delete;
  Telnet& operator=(const Telnet&) = delete;

  /// Go back to the state of a new connection.
  virtual void reset();
  /// Decode data from the host.
  /// @param data  The bytes. A command can start in one call and end in another.
  void receive(ByteView data);
  /// Return the bytes to send to the host, and empty the queue.
  Bytes take_output();

  /// Send a command without data.
  /// @param command  A value from the namespace tn.
  void send_command(std::uint8_t command);
  /// Ask the host for a sign of life. The host must answer, also if it does
  /// not know the option.
  void send_timing_mark();
  /// Return true if the host has not answered each timing mark.
  bool timing_mark_pending() const { return timing_marks_ > 0; }

  /// Return the secret texts that went into the output, and forget them.
  std::vector<Bytes> take_secrets() { return std::exchange(secrets_, {}); }
  /// Return true if the host asked for the start of TLS, but this side did
  /// not accept it.
  bool tls_refused() const { return tls_refused_; }

  /// Return true if this side uses an option.
  bool local_enabled(std::uint8_t opt) const { return local_[opt] == State::Yes; }
  /// Return true if the host uses an option.
  bool remote_enabled(std::uint8_t opt) const { return remote_[opt] == State::Yes; }

  /// Set the variables for the NEW-ENVIRON option.
  void set_environment(std::vector<EnvironmentVariable> variables) { environment_ = std::move(variables); }

 protected:
  /// Tell if this side can use an option that the host asks for (DO).
  virtual bool accept_local(std::uint8_t opt) const = 0;
  /// Tell if the host can use an option that it offers (WILL).
  virtual bool accept_remote(std::uint8_t opt) const = 0;
  /// Use WILL, WONT, DO or DONT from the host.
  virtual void on_option(std::uint8_t verb, std::uint8_t opt);
  /// Use the data between the commands. The escape bytes are removed.
  virtual void on_data(ByteView data) = 0;
  /// Use the end of a record (EOR).
  virtual void on_record_end() {}
  /// Use a command without data that is not the end of a record.
  /// @param command  A value from the namespace tn.
  virtual void on_command(std::uint8_t command) { static_cast<void>(command); }
  /// Learn that the state of an option changed.
  /// @param opt  The option.
  virtual void on_option_changed(std::uint8_t opt) { static_cast<void>(opt); }
  /// Use a subnegotiation that this class does not know.
  /// @param opt   The option.
  /// @param data  The bytes after the option.
  virtual void on_subnegotiation(std::uint8_t opt, ByteView data) {
    static_cast<void>(opt);
    static_cast<void>(data);
  }
  /// Learn which variables the host asks for, before the answer goes out. A
  /// derived class can change the names and the variables.
  /// @param wanted  The type and the name of each variable. An empty name
  ///                asks for all variables of a type, and an empty list asks
  ///                for all variables. The values are empty.
  virtual void on_environment_request(std::vector<EnvironmentVariable>& wanted) { static_cast<void>(wanted); }
  /// Return the name for the next TERMINAL-TYPE answer.
  virtual std::string next_terminal_type() = 0;

  /// Tell the host that this side starts or stops an option.
  void request_local(std::uint8_t opt, bool enable);
  /// Ask the host to start or stop an option.
  void request_remote(std::uint8_t opt, bool enable);
  /// Tell the host that the variables for the NEW-ENVIRON option changed.
  /// Nothing happens if the host does not use the option.
  void send_environment_change();
  /// Send data. Each X'FF' is sent two times.
  void send_data(ByteView data);
  /// Send a record: the data, then EOR.
  void send_record(ByteView data);
  /// Send a subnegotiation.
  /// @param opt   The option.
  /// @param data  The bytes after the option.
  void send_subnegotiation(std::uint8_t opt, ByteView data);

 private:
  /// The states of one option on one side (RFC 1143).
  enum class State : std::uint8_t { No, Yes, WantNo, WantYes };
  /// The position in the input.
  enum class Parse : std::uint8_t { Data, Iac, Option, SubOption, SubData, SubIac };

  void send_option(std::uint8_t verb, std::uint8_t opt);
  void request(State& state, std::uint8_t opt, bool enable, std::uint8_t on, std::uint8_t off);
  void on_offer(State& state, std::uint8_t opt, bool enable, bool accept, std::uint8_t on, std::uint8_t off);
  void on_suboption();
  void send_environment(ByteView request);
  void send_variables(std::uint8_t command, const std::vector<EnvironmentVariable>& wanted);

  std::array<State, 256> local_{};
  std::array<State, 256> remote_{};
  Parse parse_ = Parse::Data;
  std::uint8_t verb_ = 0;
  std::uint8_t suboption_ = 0;
  Bytes subdata_;
  Bytes output_;
  std::vector<Bytes> secrets_;
  int timing_marks_ = 0;
  bool tls_refused_ = false;
  std::vector<EnvironmentVariable> environment_;
};

}  // namespace openpcomm
