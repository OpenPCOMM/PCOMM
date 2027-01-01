// SPDX-License-Identifier: AGPL-3.0-only
// TLS with mbedTLS: on systems other than Windows, on Windows versions
// without TLS 1.2, and for certificates in files.
#include <mbedtls/error.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "tls_engine.h"

namespace openpcomm {

namespace {

/// The flags of mbedTLS for each problem. The first ones are the most
/// important for the user.
constexpr struct {
  std::uint32_t flags;
  TlsProblem problem;
} kProblems[] = {
    {MBEDTLS_X509_BADCERT_REVOKED, TlsProblem::Revoked},
    {MBEDTLS_X509_BADCERT_EXPIRED, TlsProblem::Expired},
    {MBEDTLS_X509_BADCERT_FUTURE, TlsProblem::NotYetValid},
    {MBEDTLS_X509_BADCERT_CN_MISMATCH, TlsProblem::WrongName},
    {MBEDTLS_X509_BADCERT_NOT_TRUSTED, TlsProblem::Untrusted},
    {MBEDTLS_X509_BADCERT_BAD_MD | MBEDTLS_X509_BADCERT_BAD_KEY, TlsProblem::Weak},
};

/// Read a file for the functions of mbedTLS. They need a zero at the end of
/// a PEM text, but not at the end of other data.
/// @param path   The path.
/// @param parse  Gets the data and its size, and returns a code of mbedTLS.
template <typename Parse>
int parse_file(const std::string& path, Parse parse) {
  std::string content = load_file(path);
  if (content.empty()) {
    return MBEDTLS_ERR_X509_FILE_IO_ERROR;
  }
  const bool text = content.find("-----BEGIN ") != std::string::npos;
  const int result = parse(reinterpret_cast<const unsigned char*>(content.c_str()), content.size() + (text ? 1 : 0));
  // The file can contain a private key.
  mbedtls_platform_zeroize(content.data(), content.size());
  return result;
}

/// Add the certificates in a file to a list.
int parse_certificates(mbedtls_x509_crt& list, const std::string& path) {
  return parse_file(path, [&list](const unsigned char* data, std::size_t size) {
    return mbedtls_x509_crt_parse(&list, data, size);
  });
}

/// A session of mbedTLS.
struct MbedTlsSession final : TlsSession {
  MbedTlsSession() { mbedtls_ssl_session_init(&data); }
  ~MbedTlsSession() override { mbedtls_ssl_session_free(&data); }
  MbedTlsSession(const MbedTlsSession&) = delete;
  MbedTlsSession& operator=(const MbedTlsSession&) = delete;

  mbedtls_ssl_session data;
};

class MbedTlsEngine final : public TlsEngine {
 public:
  /// Refer to the base class.
  MbedTlsEngine(const TlsSettings& settings, std::string host) : TlsEngine(settings, std::move(host)) {
    info_.library = "mbedTLS";
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&config_);
    mbedtls_x509_crt_init(&issuers_);
    mbedtls_x509_crt_init(&certificate_);
    mbedtls_pk_init(&key_);
  }
  ~MbedTlsEngine() override {
    mbedtls_ssl_free(&ssl_);
    mbedtls_ssl_config_free(&config_);
    mbedtls_x509_crt_free(&issuers_);
    mbedtls_x509_crt_free(&certificate_);
    mbedtls_pk_free(&key_);
  }

  void start() override;
  void send(ByteView data) override;
  void close() override { mbedtls_ssl_close_notify(&ssl_); }
  std::shared_ptr<TlsSession> session() const override { return session_; }

 protected:
  void step() override;

 private:
  bool load_issuers();
  bool load_client_certificate();
  bool check(int result, const char* text, TlsProblem problem = TlsProblem::Settings);
  int verify(mbedtls_x509_crt& certificate, int depth, std::uint32_t& flags);
  void handshake();
  void keep_session();

  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config config_;
  mbedtls_x509_crt issuers_;
  mbedtls_x509_crt certificate_;
  mbedtls_pk_context key_;
  std::shared_ptr<MbedTlsSession> session_;
  std::uint32_t chain_flags_ = 0;  ///< The problems of the certificates above the one of the host.
  std::size_t used_ = 0;           ///< The number of used bytes in input_.
};

/// Examine the result of a function of mbedTLS.
/// @param result   The result. A negative value is an error.
/// @param text     The start of the message.
/// @param problem  The problem to report.
/// @return True if there is no error.
bool MbedTlsEngine::check(int result, const char* text, TlsProblem problem) {
  if (result < 0) {
    char detail[160];
    mbedtls_strerror(result, detail, sizeof detail);
    char code[24];
    std::snprintf(code, sizeof code, " (-0x%04x)", static_cast<unsigned>(-result));
    fail(problem, std::string(text) + " " + detail + code);
  }
  return result >= 0;
}

/// Read the certificates of the issuers from the system and from a file.
bool MbedTlsEngine::load_issuers() {
  for (const Bytes& der : system_issuers()) {
    // An old certificate with an unknown method is not a problem.
    mbedtls_x509_crt_parse_der(&issuers_, der.data(), der.size());
  }
  return settings_.issuer_file.empty() ||
         check(parse_certificates(issuers_, settings_.issuer_file),
               "The program cannot read the file with the certificates of the issuers.");
}

/// Read the certificate and the private key of the user.
bool MbedTlsEngine::load_client_certificate() {
  const std::string path = settings_.client_file();
  if (path.empty()) {
    if (!settings_.client_certificate.empty() && settings_.client_certificate != "auto") {
      fail(TlsProblem::Settings,
           "On this computer, the program can use a personal certificate only from a file. Select the file in the "
           "settings.");
      return false;
    }
    return true;
  }
  return check(parse_certificates(certificate_, path),
               "The program cannot read the file with your certificate.") &&
         check(parse_file(path,
                          [this](const unsigned char* data, std::size_t size) {
                            return mbedtls_pk_parse_key(&key_, data, size,
                                                        reinterpret_cast<const unsigned char*>(key_password_.data()),
                                                        key_password_.size());
                          }),
               "The program cannot read your private key. Examine the password.") &&
         check(mbedtls_ssl_conf_own_cert(&config_, &certificate_, &key_),
               "The program cannot use your certificate.");
}

void MbedTlsEngine::start() {
  if (psa_crypto_init() != PSA_SUCCESS) {
    fail(TlsProblem::Settings, "This computer does not give the random numbers that TLS needs.");
    return;
  }
  if (!check(mbedtls_ssl_config_defaults(&config_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT),
             "TLS cannot start.") ||
      !load_issuers() || !load_client_certificate()) {
    return;
  }
  mbedtls_ssl_conf_authmode(&config_, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&config_, &issuers_, nullptr);
  mbedtls_ssl_conf_verify(
      &config_,
      [](void* self, mbedtls_x509_crt* certificate, int depth, std::uint32_t* flags) {
        return static_cast<MbedTlsEngine*>(self)->verify(*certificate, depth, *flags);
      },
      this);
  if (!check(mbedtls_ssl_setup(&ssl_, &config_), "TLS cannot start.") ||
      !check(mbedtls_ssl_set_hostname(&ssl_, host_.c_str()), "TLS cannot use this host name.")) {
    return;
  }
  if (const auto* const resumed = dynamic_cast<const MbedTlsSession*>(resumed_.get()); resumed != nullptr) {
    // An error is not important: a new session starts.
    mbedtls_ssl_set_session(&ssl_, &resumed->data);
  }
  mbedtls_ssl_set_bio(
      &ssl_, this,
      [](void* self, const unsigned char* data, std::size_t size) {
        append(static_cast<MbedTlsEngine*>(self)->output_, {data, size});
        return static_cast<int>(size);
      },
      [](void* self, unsigned char* data, std::size_t size) {
        auto& engine = *static_cast<MbedTlsEngine*>(self);
        const std::size_t count = std::min(size, engine.input_.size() - engine.used_);
        if (count == 0) {
          return MBEDTLS_ERR_SSL_WANT_READ;
        }
        std::memcpy(data, engine.input_.data() + engine.used_, count);
        engine.used_ += count;
        return static_cast<int>(count);
      },
      nullptr);
  step();
}

/// Examine one certificate. mbedTLS calls this for the certificate of the
/// root first, and for the one of the host last.
/// @param certificate  The certificate.
/// @param depth        0 for the certificate of the host.
/// @param flags        The problems. The function changes them.
int MbedTlsEngine::verify(mbedtls_x509_crt& certificate, int depth, std::uint32_t& flags) {
  if (depth > 0) {
    chain_flags_ |= std::exchange(flags, 0);
    return 0;
  }
  flags |= chain_flags_;
  info_.certificate = read_certificate({certificate.raw.p, certificate.raw.len});
  TlsProblem problem = flags == 0 ? TlsProblem::None : TlsProblem::Invalid;
  for (const auto& item : kProblems) {
    if ((flags & item.flags) != 0) {
      problem = item.problem;
      break;
    }
  }
  if (accept(problem)) {
    flags = 0;
  }
  return 0;
}

/// Keep the data to continue this session in a different connection.
void MbedTlsEngine::keep_session() {
  auto session = std::make_shared<MbedTlsSession>();
  if (mbedtls_ssl_get_session(&ssl_, &session->data) == 0) {
    session_ = std::move(session);
  }
}

/// Continue the start of TLS.
void MbedTlsEngine::handshake() {
  const int result = mbedtls_ssl_handshake(&ssl_);
  if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE) {
    return;
  }
  // The check of the certificate gives a better message than mbedTLS.
  if (state_ == State::Failed || !check(result, "The secure connection did not start.", TlsProblem::Protocol)) {
    return;
  }
  info_.protocol = mbedtls_ssl_get_version(&ssl_);
  info_.cipher = mbedtls_ssl_get_ciphersuite(&ssl_);
  state_ = State::Open;
  // With TLS 1.3, the data is in the tickets that come later.
  if (mbedtls_ssl_get_version_number(&ssl_) == MBEDTLS_SSL_VERSION_TLS1_2) {
    keep_session();
  }
}

void MbedTlsEngine::step() {
  used_ = 0;
  if (state_ == State::Start) {
    handshake();
  }
  while (state_ == State::Open) {
    std::uint8_t buffer[16 * 1024];
    const std::size_t before = used_;
    const int result = mbedtls_ssl_read(&ssl_, buffer, sizeof buffer);
    if (result > 0) {
      append(data_, {buffer, static_cast<std::size_t>(result)});
    } else if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE) {
      // mbedTLS has this result also before it reads a session ticket of
      // TLS 1.3, although all of its bytes are in the input.
      if (used_ == before) {
        break;
      }
    } else if (result == 0 || result == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
      state_ = State::Closed;
    } else if (result == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
      keep_session();
    } else {
      check(result, "The secure connection ended with an error.", TlsProblem::Protocol);
    }
  }
  input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(used_));
}

void MbedTlsEngine::send(ByteView data) {
  while (!data.empty()) {
    const int result = mbedtls_ssl_write(&ssl_, data.data(), data.size());
    if (!check(result, "The secure connection ended with an error.", TlsProblem::Protocol)) {
      return;
    }
    data = data.subspan(static_cast<std::size_t>(result));
  }
}

}  // namespace

std::unique_ptr<TlsEngine> make_mbedtls_engine(const TlsSettings& settings, const std::string& host) {
  return std::make_unique<MbedTlsEngine>(settings, host);
}

}  // namespace openpcomm
