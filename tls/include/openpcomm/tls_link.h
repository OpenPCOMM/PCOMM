// SPDX-License-Identifier: AGPL-3.0-only
// Adds security to a different link.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "openpcomm/link.h"
#include "openpcomm/tls.h"

namespace openpcomm {

class TlsEngine;
class StartTls;

/// A secure connection that uses a different link to move the bytes. The
/// state is Open only after the check of the certificate. Thus a session
/// cannot send data to an incorrect host.
class TlsLink : public Link {
 public:
  using Clock = std::chrono::steady_clock;
  /// Makes the object that does TLS.
  using EngineFactory =
      std::function<std::unique_ptr<TlsEngine>(const TlsSettings& settings, const std::string& host)>;

  /// @param link      The link to the host.
  /// @param settings  The settings. Their start must not be Never.
  /// @param host      The name that the certificate must have.
  /// @param factory   A function for tests. Without it, the class selects
  ///                  the TLS of Windows or mbedTLS.
  TlsLink(std::unique_ptr<Link> link, TlsSettings settings, std::string host, EngineFactory factory = {});
  ~TlsLink() override;

  void open() override;
  void close() override;
  std::vector<std::uint8_t> poll() override;
  void send(std::span<const std::uint8_t> data) override;
  std::size_t unsent() const override { return link_->unsent(); }
  void finish() override;
  bool ended() const override { return ended_; }
  std::unique_ptr<Link> other_port(int port) const override { return link_->other_port(port); }
  void set_window(void* window, unsigned message) override { link_->set_window(window, message); }
  /// A problem with the certificate or the settings stays until the user
  /// changes something.
  bool can_retry() const override { return problem_ == TlsProblem::None || problem_ == TlsProblem::Protocol; }

  /// Use a password for the file with the private key of the user.
  void set_key_password(std::string password) { key_password_ = std::move(password); }
  /// Trust a certificate for the next connections.
  /// @param fingerprint  The fingerprint of the certificate.
  void trust(std::string fingerprint) { settings_.trusted_certificate = std::move(fingerprint); }

  /// Return the data to continue this session in a new connection, or nullptr.
  /// A host with FTP uses this to know that two connections have the same
  /// user.
  std::shared_ptr<TlsSession> session() const;
  /// Continue a session of a link with the same host name and the same
  /// settings. The host can refuse it, and then a new session starts.
  void resume(std::shared_ptr<TlsSession> session) { resumed_ = std::move(session); }

  /// Return the cause if the connection failed because of TLS.
  TlsProblem problem() const { return problem_; }
  /// Return the properties of the connection. They are also there after a
  /// problem with the certificate.
  const TlsInfo& info() const { return info_; }

  /// The longest time for the start of TLS.
  static constexpr std::chrono::seconds kStartTime{30};

 private:
  void start_engine();
  void start_step(Bytes& bytes);
  void flush();
  void fail(TlsProblem problem, std::string error);

  std::unique_ptr<Link> link_;
  TlsSettings settings_;
  std::string host_;
  EngineFactory factory_;
  std::string key_password_;
  std::shared_ptr<TlsSession> resumed_;
  std::unique_ptr<StartTls> start_;
  std::unique_ptr<TlsEngine> engine_;
  bool ended_ = false;
  Bytes queue_;  ///< The data to send after the start of TLS.
  Clock::time_point start_time_{};
  TlsProblem problem_ = TlsProblem::None;
  TlsInfo info_;
};

}  // namespace openpcomm
