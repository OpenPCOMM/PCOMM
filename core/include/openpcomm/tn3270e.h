// SPDX-License-Identifier: AGPL-3.0-only
// The TN3270 (RFC 1576, and RFC 1646 for printers) and TN3270E (RFC 2355)
// protocols.
#pragma once

#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/telnet.h"

namespace openpcomm {

/// The result of a 3270 command from the host.
enum class CommandResult {
  Done,        ///< The command is complete. It has no reply data.
  Replied,     ///< The command is complete, and the reply data is an answer.
  BadCommand,  ///< The command is not correct (Command Reject).
  BadAddress,  ///< An address or an order is not correct (Operation Check).
};

/// The screen sizes that an SNA BIND gives.
struct BindImage {
  int default_rows = 24, default_columns = 80;
  int alternate_rows = 24, alternate_columns = 80;
  bool has_sizes = false;    ///< False if the BIND does not change the sizes.
  bool has_alternate = true; ///< False if the alternate size is the size of the terminal.
  Bytes application;         ///< The name of the host application, in EBCDIC.
};

/// Receives the decoded data of a TN3270 connection.
class Tn3270Receiver {
 public:
  virtual ~Tn3270Receiver() = default;
  /// Do a 3270 command.
  /// @param record  The command and its data.
  virtual CommandResult on_3270(ByteView record) = 0;
  /// Use a part of a print job that is an SNA character string (LU 1).
  virtual CommandResult on_scs(ByteView data) {
    static_cast<void>(data);
    return CommandResult::BadCommand;
  }
  /// Learn that the host completed a print job.
  virtual void on_end_of_job() {}
  /// Show text from the SNA control point.
  virtual void on_sscp(ByteView text) = 0;
  /// Show text from a host program that does not use 3270 data.
  virtual void on_nvt(ByteView text) = 0;
  /// Learn that the host uses a different type of data now.
  virtual void on_mode_changed() = 0;
  /// Learn that a host application started a session.
  virtual void on_bind(const BindImage& bind) = 0;
  /// Learn that the host application ended the session.
  virtual void on_unbind() = 0;
  /// Learn if the host lets the user send data (contention resolution).
  /// @param permitted  True if the user can send.
  virtual void on_send_permission(bool permitted) = 0;
  /// The host wants to start to send (contention resolution).
  /// @return True if the terminal agrees.
  virtual bool on_bid() = 0;
};

/// The client side of TN3270E. It goes back to TN3270 if the host does not
/// have TN3270E.
class Tn3270e : public Telnet {
 public:
  /// The functions that TN3270E can negotiate.
  enum Function : std::uint8_t {
    BindImageFunction = 0,
    DataStreamControl = 1,
    Responses = 2,
    ScsControlCodes = 3,
    SysReq = 4,
    ContentionResolution = 5,
    FunctionCount = 6,
  };
  using Functions = std::bitset<FunctionCount>;

  /// The type of data that the host and the terminal use now.
  enum class Mode {
    Nvt,      ///< Text, before or without 3270 data.
    Tn3270,   ///< 3270 data without TN3270E.
    Unbound,  ///< TN3270E without a host application.
    Bound,    ///< TN3270E with 3270 data.
    Sscp,     ///< TN3270E with text for the SNA control point.
  };

  /// The settings of a connection.
  struct Options {
    /// The terminal type, for example IBM-3279-2-E or IBM-DYNAMIC.
    std::string terminal_type = "IBM-3279-2-E";
    /// The LU names or pool names, in the order to try them. It can be empty.
    std::vector<std::string> lu_names;
    /// The host application for express logon. Refer to Session3270.
    std::string express_application = {};
    /// False to use only TN3270.
    bool tn3270e = true;
    /// The functions to ask for.
    Functions functions = default_functions();
    /// True for a printer session.
    bool printer = false;
    /// The LU name of a display session. The host then gives the printer of
    /// this display, and the list of LU names has no function.
    std::string display_lu = {};
  };

  /// Return the functions for a display session.
  static Functions default_functions();
  /// Return the functions for a printer session.
  static Functions printer_functions();

  /// @param options   The settings.
  /// @param receiver  The object that gets the data. It must live longer
  ///                  than this object.
  Tn3270e(Options options, Tn3270Receiver& receiver);

  void reset() override;

  /// Return the type of data that is in use.
  Mode mode() const { return mode_; }
  /// Return true if 3270 data can go to the host.
  bool in_3270() const { return mode_ == Mode::Tn3270 || mode_ == Mode::Bound; }
  /// Return the name of the LU that the host gave, or an empty text.
  const std::string& lu_name() const { return lu_name_; }
  /// Return the functions that the host and this side agreed to.
  Functions functions() const { return functions_; }
  /// Return the message for the last LU that the host refused.
  const std::string& reject_reason() const { return reject_reason_; }

  /// Set the host application for express logon and tell the host.
  void set_express_application(const std::string& application);

  /// Send 3270 data or text for the control point, as the mode tells.
  /// @param record  The data without a header.
  void send(ByteView record);
  /// Send a record for the SNA character string of a printer session.
  /// @param record  The data without a header.
  void send_scs(ByteView record);
  /// Return true if the host tells the end of each print job.
  bool host_ends_jobs() const { return host_ends_jobs_ || functions_[ScsControlCodes] || functions_[DataStreamControl]; }
  /// Send text in the Nvt mode.
  void send_text(ByteView text);
  /// Send the ATTN key.
  void send_attention();
  /// Send the SYSREQ key.
  /// @return False if the host does not have this function. Then the
  ///         caller sends the key as 3270 data.
  bool send_sysreq();

 protected:
  bool accept_local(std::uint8_t opt) const override;
  bool accept_remote(std::uint8_t opt) const override;
  void on_data(ByteView data) override;
  void on_record_end() override;
  void on_command(std::uint8_t command) override;
  void on_option_changed(std::uint8_t opt) override;
  void on_subnegotiation(std::uint8_t opt, ByteView data) override;
  std::string next_terminal_type() override;

 private:
  void set_mode(Mode mode);
  void make_environment();
  void request_device();
  void send_functions(std::uint8_t verb, Functions functions);
  void on_device_type(ByteView data);
  void on_functions(ByteView data);
  void on_enhanced_record();
  void on_printer_record();
  void send_data_record(std::uint8_t type, ByteView record);
  void send_enhanced(std::uint8_t type, std::uint8_t response, int sequence, ByteView data);
  void respond(ByteView header, CommandResult result);

  Options options_;
  Tn3270Receiver& receiver_;
  Mode mode_ = Mode::Nvt;
  Bytes record_;
  Functions functions_;
  bool negotiated_ = false;       ///< The function negotiation is complete.
  bool refused_ = false;          ///< TN3270E failed. Use TN3270.
  bool terminal_type_sent_ = false;
  bool bound_ = false;
  bool host_ends_jobs_ = false;   ///< A TN3270 host told the end of a print job.
  std::size_t lu_index_ = 0;
  int sequence_ = 0;
  std::string lu_name_;
  std::string reject_reason_;
};

}  // namespace openpcomm
