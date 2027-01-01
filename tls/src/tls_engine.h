// SPDX-License-Identifier: AGPL-3.0-only
// The base class of the code that does TLS. It does no input or output.
#pragma once

#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "openpcomm/tls.h"

namespace openpcomm {

/// The client side of one TLS connection. Encrypted bytes from the host go
/// in with receive(), and the ones for the host come out of take_output().
class TlsEngine {
 public:
  enum class State : std::uint8_t {
    Start,   ///< The two sides agree on the keys.
    Open,    ///< The certificate is correct. Data can move.
    Closed,  ///< The host ended the connection in the correct way.
    Failed,  ///< Refer to problem() and error().
  };

  /// @param settings  The settings.
  /// @param host      The name that the certificate must have.
  TlsEngine(const TlsSettings& settings, std::string host) : settings_(settings), host_(std::move(host)) {}
  virtual ~TlsEngine() = default;
  TlsEngine(const TlsEngine&) = delete;
  TlsEngine& operator=(const TlsEngine&) = delete;

  /// Make the first bytes for the host.
  virtual void start() = 0;
  /// Use bytes from the host.
  void receive(ByteView bytes);
  /// Encrypt data for the host. The state must be Open.
  virtual void send(ByteView data) = 0;
  /// Tell the host that the connection ends.
  virtual void close() = 0;
  /// Return the data to continue this session in a new connection, or
  /// nullptr. Refer to TlsLink::session().
  virtual std::shared_ptr<TlsSession> session() const = 0;
  /// Continue the session of a different connection to the same host. Call
  /// it before start().
  void resume(std::shared_ptr<TlsSession> session) { resumed_ = std::move(session); }

  /// Use a password for the file with the private key of the user.
  void set_key_password(std::string password) { key_password_ = std::move(password); }

  State state() const { return state_; }
  TlsProblem problem() const { return problem_; }
  const std::string& error() const { return error_; }
  const TlsInfo& info() const { return info_; }
  /// Return the bytes to send to the host, and empty the queue.
  Bytes take_output() { return std::exchange(output_, {}); }
  /// Return the data from the host, and empty the queue.
  Bytes take_data() { return std::exchange(data_, {}); }

 protected:
  /// Use the bytes in input_. Remove the used bytes from it.
  virtual void step() = 0;
  /// End with an error.
  void fail(TlsProblem problem, std::string error);
  /// Look at the result of the check of the certificate.
  /// @param problem  The problem, or None.
  /// @return True if the connection can continue. A certificate that the
  ///         user trusts has no effective problem.
  bool accept(TlsProblem problem);

  const TlsSettings settings_;
  const std::string host_;
  std::string key_password_;
  std::shared_ptr<TlsSession> resumed_;  ///< The session to continue, or nullptr.
  State state_ = State::Start;
  TlsInfo info_;
  Bytes input_;
  Bytes output_;
  Bytes data_;

 private:
  TlsProblem problem_ = TlsProblem::None;
  std::string error_;
  bool first_ = true;  ///< No byte arrived.
};

/// Make an engine that uses mbedTLS.
std::unique_ptr<TlsEngine> make_mbedtls_engine(const TlsSettings& settings, const std::string& host);
/// Make an engine that uses the TLS of Windows.
/// @return nullptr if this Windows does not have TLS 1.2, or if the settings
///         need files.
std::unique_ptr<TlsEngine> make_windows_engine(const TlsSettings& settings, const std::string& host);

/// Return the certificates of the issuers that this computer trusts, in the
/// DER format.
std::vector<Bytes> system_issuers();

/// Open a file to read it.
/// @param path  The path. On Windows it can be UTF-8 or the code page of
///              Windows.
/// @return nullptr if there is an error.
std::FILE* open_file(const std::string& path);

/// Read a file with certificates or a private key.
/// @param path  The path. Refer to open_file().
/// @return The content, or an empty text if there is an error.
std::string load_file(const std::string& path);

}  // namespace openpcomm
