// SPDX-License-Identifier: AGPL-3.0-only
// A certificate authority and a TLS host for the tests. They have no files
// and no network.
#pragma once

#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <memory>
#include <string>
#include <utility>

#include "openpcomm/bytes.h"
#include "openpcomm/link.h"

namespace openpcomm::test_host {

/// A certificate and its private key.
class Identity {
 public:
  /// The properties of a new certificate.
  struct Options {
    std::string name;               ///< The common name, and the name of the host.
    const Identity* issuer = nullptr;  ///< nullptr makes a certificate that signs itself.
    bool authority = false;         ///< True if the certificate can sign others.
    std::string from = "20200101000000";
    std::string to = "20991231235959";
  };

  explicit Identity(const Options& options);
  ~Identity();
  Identity(const Identity&) = delete;
  Identity& operator=(const Identity&) = delete;

  /// Return the certificate in the DER format.
  Bytes der() const { return {certificate_.raw.p, certificate_.raw.p + certificate_.raw.len}; }
  /// Return the certificate and the key as PEM text.
  std::string pem() const;

  mbedtls_x509_crt& certificate() { return certificate_; }
  mbedtls_pk_context& key() { return key_; }

 private:
  std::string name_;
  mbedtls_x509_crt certificate_;
  mutable mbedtls_pk_context key_;
};

/// The server side of a TLS connection, which returns the data that it gets.
class Host {
 public:
  /// The settings of a host.
  struct Options {
    Identity* identity = nullptr;
    mbedtls_x509_crt* client_issuer = nullptr;  ///< The host asks for a certificate from this issuer.
    bool tls13 = true;                  ///< False for a host with only TLS 1.2.
    bool tickets = false;  ///< True to send two session tickets after the start of TLS 1.3.
  };

  explicit Host(const Options& options);
  ~Host();
  Host(const Host&) = delete;
  Host& operator=(const Host&) = delete;

  /// Use bytes from the client.
  void receive(ByteView bytes);
  /// Return the bytes for the client.
  Bytes take_output() { return std::exchange(output_, {}); }
  /// Encrypt data for the client.
  void send(const std::string& data);
  /// End the connection.
  void close() { mbedtls_ssl_close_notify(&ssl_); }

  bool open() const { return open_; }
  const std::string& received() const { return received_; }
  /// Return the name in the certificate of the client.
  std::string client_name() const;

 private:
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config config_;
  Bytes input_;
  Bytes output_;
  std::string received_;
  bool open_ = false;
};

/// A link to a Host in the same program.
class HostLink : public Link {
 public:
  /// @param options  The settings of the host.
  /// @param telnet   True if the host starts TLS with Telnet.
  explicit HostLink(Host::Options options, bool telnet = false) : options_(options), telnet_(telnet) {}

  void open() override;
  void close() override { set_state(LinkState::Closed); }
  Bytes poll() override;
  void send(std::span<const std::uint8_t> data) override;
  /// End the connection, as a broken network does.
  /// @param error  The error of the network.
  void break_down(const std::string& error) { set_state(LinkState::Failed, error); }

  Host& host() { return *host_; }
  Bytes clear_text;   ///< The bytes that the client sent before TLS.
  Bytes telnet_answer;  ///< The answer of the host to these bytes, if it is not the usual one.

 private:
  Host::Options options_;
  bool telnet_;
  bool secure_ = false;
  std::unique_ptr<Host> host_;
  Bytes to_client_;
};

}  // namespace openpcomm::test_host
