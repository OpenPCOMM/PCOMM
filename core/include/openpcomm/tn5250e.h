// SPDX-License-Identifier: AGPL-3.0-only
// The TN5250 (RFC 1205) and TN5250E (RFC 4777) protocols.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/sign_on.h"
#include "openpcomm/telnet.h"

namespace openpcomm {

/// The operation codes of a 5250 record (RFC 1205, section 3).
enum class Opcode5250 : std::uint8_t {
  None = 0,
  Invite = 1,
  Output = 2,
  PutGet = 3,
  SaveScreen = 4,
  RestoreScreen = 5,
  ReadImmediate = 6,
  ReadScreen = 8,
  CancelInvite = 10,
  MessageLightOn = 11,
  MessageLightOff = 12,
};

/// The flags of a 5250 record.
namespace record_flag {
inline constexpr std::uint8_t kError = 0x80, kAttention = 0x40, kSystemRequest = 0x04, kTestRequest = 0x02,
                              kHelp = 0x01;
}  // namespace record_flag

/// One record between the host and the terminal.
struct Record5250 {
  Opcode5250 opcode = Opcode5250::None;
  std::uint8_t flags = 0;  ///< Values from the namespace record_flag.
  Bytes data;

  bool operator==(const Record5250&) const = default;
};

/// The answer of the host to the request for a device and for a sign-on.
struct StartupResponse {
  std::string code;    ///< Four characters, for example I902.
  std::string system;  ///< The name of the host.
  std::string device;  ///< The name of the device, or an empty text.

  /// Return true if the session started.
  bool success() const;
  /// Return a sentence that explains the code.
  /// @param kerberos  True if the sign-on used Kerberos. Some codes then
  ///                  have a different meaning.
  std::string message(bool kerberos = false) const;
};

/// The settings for the automatic sign-on.
struct SignOn {
  /// The method that hides the password.
  enum class Method : std::uint8_t {
    Des,   ///< For hosts with the password level 0 or 1.
    Sha1,  ///< For hosts with the password level 2 or 3.
    Kerberos,  ///< A ticket of the network. There is no password.
  };

  std::string user;  ///< An empty name makes the host show its sign-on screen.
  std::string password;
  Method method = Method::Sha1;
  std::string current_library;  ///< These three values can be empty.
  std::string initial_menu;
  std::string initial_program;
  /// Gets a Kerberos ticket for the host. Each connection needs a new one.
  /// An empty ticket makes the host show its sign-on screen.
  std::function<std::string()> ticket = {};

  /// Return true if the settings ask for an automatic sign-on.
  bool active() const { return method == Method::Kerberos || !user.empty(); }
  /// Return true if the sign-on needs the password of the user.
  bool needs_password() const { return method != Method::Kerberos && !user.empty(); }
};

/// The settings of a printer device. An empty text does not go to the host.
struct PrinterDevice {
  /// The value of a paper source for no source, and for the one of the model.
  static constexpr std::uint8_t kNone = 0xff, kOfModel = 0;

  std::string message_queue;
  std::string message_library;
  std::string font;
  std::string model;                 ///< The manufacturer type and model, for example *IBM42023.
  std::optional<bool> transform;     ///< True if the host changes the data for the model.
  char form_feed = 0;                ///< 'C' continuous, 'U' cut or 'A' automatic.
  std::optional<std::uint8_t> paper_source1, paper_source2, envelope;  ///< The index from RFC 4777, section 8.
  std::optional<bool> ascii899;      ///< True if the printer has the ASCII code page 899.
  std::string custom_object;         ///< The customizing object for the host, and its library.
  std::string custom_library;

  bool operator==(const PrinterDevice&) const = default;
};

/// Receives the decoded data of a TN5250 connection.
class Tn5250Receiver {
 public:
  virtual ~Tn5250Receiver() = default;
  /// Use a record for the display.
  virtual void on_5250(const Record5250& record) = 0;
  /// Show text from a host that does not use 5250 data.
  virtual void on_text(ByteView text) = 0;
  /// Learn the answer of the host to the request for a device.
  virtual void on_startup(const StartupResponse& response) { static_cast<void>(response); }
  /// Use a part of a print job.
  /// @param data  The SCS data.
  /// @param last  True for the record after the last part of a job.
  /// @return True if the part is complete. Then the host sends the next one.
  virtual bool on_print(ByteView data, bool last) {
    static_cast<void>(data);
    static_cast<void>(last);
    return true;
  }
};

/// The client side of TN5250E for displays and printers.
class Tn5250e : public Telnet {
 public:
  /// The settings of a connection.
  struct Options {
    std::string terminal_type = "IBM-3179-2";
    /// The device names, in the order to try them. It can be empty. In a
    /// name, the character = is a place for 1 to 9 and A to Z.
    std::vector<std::string> device_names;
    std::string associated_printer;
    /// The host code page. The host makes its keyboard type from it.
    int code_page = 37;
    std::optional<SignOn> sign_on;
    std::optional<PrinterDevice> printer;  ///< A value makes a printer session.
    /// The source of the random number of this side.
    std::function<Block8()> seed = random_seed;
  };

  /// @param options   The settings.
  /// @param receiver  The object that gets the data. It must live longer
  ///                  than this object.
  Tn5250e(Options options, Tn5250Receiver& receiver);

  void reset() override;

  /// Return true if the two sides use records. Before that, all data is text.
  bool in_records() const { return remote_enabled(option::kEndOfRecord); }
  /// Return the device name from the host, or the name that this side asks for.
  const std::string& device_name() const { return device_name_; }

  /// Return true if the automatic sign-on uses Kerberos.
  bool uses_kerberos() const { return options_.sign_on && options_.sign_on->method == SignOn::Method::Kerberos; }
  /// Use a password for the automatic sign-on of the next connections.
  void set_password(const std::string& password);

  /// Send a record to the host.
  void send(const Record5250& record);
  /// Send text in a connection without records.
  void send_text(ByteView text) { send_data(text); }

 protected:
  bool accept_local(std::uint8_t opt) const override;
  bool accept_remote(std::uint8_t opt) const override;
  void on_data(ByteView data) override;
  void on_record_end() override;
  void on_environment_request(std::vector<EnvironmentVariable>& wanted) override;
  std::string next_terminal_type() override;

 private:
  void make_environment();
  void add_password(std::vector<EnvironmentVariable>& out) const;
  void add_sign_on(std::vector<EnvironmentVariable>& out) const;
  void add_printer(std::vector<EnvironmentVariable>& out) const;
  void on_startup_record(ByteView record);
  void on_print_record(ByteView record, std::size_t header_end);

  Options options_;
  Tn5250Receiver& receiver_;
  std::vector<std::string> names_;  ///< The device names without the = character.
  std::size_t name_index_ = 0;
  bool name_sent_ = false;
  bool sign_on_refused_ = false;
  std::string device_name_;
  Block8 server_seed_{};
  Bytes record_;
};

}  // namespace openpcomm
