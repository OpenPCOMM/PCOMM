// SPDX-License-Identifier: AGPL-3.0-only
// A client for FTP hosts (RFC 959), with TLS (RFC 4217).
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/ftp_list.h"
#include "openpcomm/ftp_reply.h"
#include "openpcomm/ftp_settings.h"
#include "openpcomm/tls_link.h"
#include "openpcomm/transfer.h"

namespace openpcomm {

/// The data to connect to an FTP host.
struct FtpLogin {
  std::string host;
  int port = FtpSettings::kPort;
  FtpSecurity security = FtpSecurity::Explicit;
  std::string user = {};
  std::string password = {};
  std::string account = {};  ///< Only a small number of hosts ask for it.
  TlsSettings tls = {};      ///< The certificates. The start has no function.
};

/// Changes the ends of the lines of a text file. FTP uses CR LF.
class FtpText {
 public:
  /// Return text for the host: a line that ends with LF gets CR LF.
  Bytes to_host(ByteView data);
  /// Return text from the host with LF at the ends of the lines.
  /// @param last  True if no more data comes.
  Bytes to_line_feeds(ByteView data, bool last);

 private:
  bool after_return_ = false;  ///< True if the last byte was CR.
};

/// Does one operation after the other on an FTP host. No function waits for
/// the host: the owner calls run() again and again.
class FtpClient {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State : std::uint8_t {
    Closed,
    Starting,  ///< The program connects and sends the password.
    Ready,     ///< The next operation can start.
    Busy,      ///< An operation is not complete.
    Failed,    ///< The connection ended. Refer to message().
  };
  /// Makes a link to a port of a host.
  using LinkFactory = std::function<std::unique_ptr<Link>(const std::string& host, int port)>;
  /// Gets each line that the program sends, and each line of the host. The
  /// password is not in a line.
  using Log = std::function<void(bool sent, const std::string& line)>;

  /// @param login    The host and the user.
  /// @param factory  A function for tests. Without it, the class uses TCP.
  explicit FtpClient(FtpLogin login, LinkFactory factory = {});

  void set_log(Log log) { log_ = std::move(log); }
  /// Ask for a window message when the network has news.
  void set_window(void* window, unsigned message);

  /// Start the connection.
  void open();
  /// End the connection.
  void close();
  /// Move the data that is ready.
  void run(Clock::time_point now);

  // The operations. The state must be Ready.

  /// Get the files of the folder. Refer to entries().
  void list();
  /// Go to a different folder. The names are those of an entry or a path.
  void change_folder(const std::string& name);
  /// Go to the folder above.
  void go_up();
  void make_folder(const std::string& name);
  void remove(const FtpEntry& entry);
  void rename(const std::string& old_name, const std::string& new_name);
  /// Send a command of the user, for example SITE RECFM=FB.
  void command(const std::string& line);
  /// Get a file.
  /// @param name  The name on the host.
  /// @param file  Gets the data.
  /// @param text  True to change the characters and the ends of the lines.
  void receive(const std::string& name, std::unique_ptr<TransferFile> file, bool text);
  /// Send a file.
  /// @param append  True to add the data to the end of the file of the host.
  void send(const std::string& name, std::unique_ptr<TransferFile> file, bool text, bool append = false);
  /// Stop the transfer that operates.
  void stop();

  State state() const { return state_; }
  /// Return true if the last operation is complete without an error.
  bool good() const { return good_; }
  /// Return the cause of an error, or the answer of the host.
  const std::string& message() const { return message_; }
  /// Return the folder of the host.
  const std::string& folder() const { return folder_; }
  const std::vector<FtpEntry>& entries() const { return entries_; }
  /// Return the number of bytes of the file that moved.
  std::uint64_t bytes() const { return bytes_; }

  /// Return the cause if the connection failed because of TLS.
  TlsProblem problem() const { return problem_; }
  /// Return the properties of the secure connection, or of the last one.
  const TlsInfo& info() const { return info_; }
  /// Trust a certificate for the next connections.
  void trust(std::string fingerprint) { login_.tls.trusted_certificate = std::move(fingerprint); }

  /// The longest time without data.
  static constexpr std::chrono::seconds kAnswerTime{60};

 private:
  using Handler = std::function<void(const FtpReply&)>;
  /// The second connection, which moves the files and the lists.
  struct Data {
    std::unique_ptr<Link> link;
    TlsLink* tls = nullptr;  ///< The link, if it is secure.
    std::unique_ptr<TransferFile> file;  ///< nullptr for a list.
    std::string list;
    FtpText text;
    bool sends = false;
    bool is_text = false;
    bool permitted = false;  ///< True after the host accepted the command.
    bool sent = false;       ///< True after the last byte of the file.
    bool ended = false;      ///< True after the last byte of the host.
    bool complete = false;   ///< True after the last answer of the host.
    std::string error;       ///< An error on this computer.
  };

  void send_command(const std::string& line, Handler handler, const std::string& shown = {});
  void start_tls();
  void log_in();
  void log_in_answer(const FtpReply& reply);
  void prepare();
  void ask_features();
  void ask_folder(std::function<void()> next);
  void simple(const std::string& line);
  bool begin();
  void start_data(std::string line, std::unique_ptr<Data> data);
  void open_data(const std::string& line, int port);
  void on_data_reply(const FtpReply& reply);
  bool run_data();
  void send_file();
  void take_data(ByteView bytes, bool last);
  void check_data_end();
  void finish(bool good, std::string message);
  void fail(std::string message);
  std::string to_host(const std::string& text) const;
  std::string from_host(const std::string& text);
  TlsSettings tls_settings() const;

  FtpLogin login_;
  LinkFactory factory_;
  Log log_;
  void* window_ = nullptr;
  unsigned window_message_ = 0;
  std::unique_ptr<Link> control_;
  TlsLink* tls_ = nullptr;  ///< The link control_, if it is secure.
  std::function<void()> on_open_;  ///< The work after the control link is open.
  FtpReplyReader reader_;
  Handler handler_;  ///< Gets the next answer.
  std::unique_ptr<Data> data_;
  std::shared_ptr<TlsSession> session_;  ///< The newest session, for the next data connection.
  State state_ = State::Closed;
  bool good_ = true;
  std::string message_;
  std::string folder_;
  std::vector<FtpEntry> entries_;
  std::uint64_t bytes_ = 0;
  TlsProblem problem_ = TlsProblem::None;
  TlsInfo info_;
  Clock::time_point last_{};
  Clock::time_point refused_{};  ///< When an operation ended with an error.
  bool moved_ = false;  ///< True if data moved since the last time.
  bool stopped_ = false;
  bool has_epsv_ = true;
  bool has_facts_ = false;  ///< True if the host has MLSD.
  bool utf8_ = false;       ///< True if the names of the host are UTF-8.
  char type_ = 0;           ///< The last parameter of TYPE.
};

/// Return true if a name is usually that of a text file.
bool is_text_name(const std::string& name);

/// Return a name for a file on this computer: without a path, and without
/// characters and names that Windows does not permit.
/// @param name  The name from the host.
std::string safe_file_name(const std::string& name);

}  // namespace openpcomm
