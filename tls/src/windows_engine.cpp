// SPDX-License-Identifier: AGPL-3.0-only
// TLS with the functions of Windows (SChannel). Windows gives the versions
// of TLS, the trusted issuers, the personal certificates and the smart
// cards, and an administrator can control them.
#ifdef _WIN32

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "tls_engine.h"
#include "windows_api.h"

namespace openpcomm {

namespace {

constexpr DWORD kOldVersions = SP_PROT_TLS1_0_CLIENT | SP_PROT_TLS1_1_CLIENT;
constexpr DWORD kNewVersions = SP_PROT_TLS1_2_CLIENT | SP_PROT_TLS1_3_CLIENT;

/// Get an access to TLS.
/// @param credentials   The variable for the access.
/// @param certificate   The certificate of the user, or nullptr.
/// @param flags         The flags that the two structures have.
/// @param old_versions  True to permit TLS 1.0 and 1.1.
/// @return The result of Windows.
SECURITY_STATUS acquire(CredHandle& credentials, PCCERT_CONTEXT certificate, DWORD flags, bool old_versions) {
  const auto get = [&](void* data) {
    wchar_t package[] = UNISP_NAME_W;
    TimeStamp expires;
    return security_functions()->AcquireCredentialsHandleW(nullptr, package, SECPKG_CRED_OUTBOUND, nullptr, data,
                                                           nullptr, nullptr, &credentials, &expires);
  };
  const DWORD versions = kNewVersions | (old_versions ? kOldVersions : 0);
  // TLS 1.3 needs the new structure, which Windows 10 has.
  TLS_PARAMETERS parameters{};
  parameters.grbitDisabledProtocols = ~versions;
  SCH_CREDENTIALS modern{};
  modern.dwVersion = SCH_CREDENTIALS_VERSION;
  modern.cCreds = certificate != nullptr ? 1 : 0;
  modern.paCred = &certificate;
  modern.dwFlags = flags;
  modern.cTlsParameters = 1;
  modern.pTlsParameters = &parameters;
  SECURITY_STATUS status = get(&modern);
  if (status != SEC_E_OK) {
    SCHANNEL_CRED old{};
    old.dwVersion = SCHANNEL_CRED_VERSION;
    old.cCreds = modern.cCreds;
    old.paCred = &certificate;
    old.dwFlags = flags;
    old.grbitEnabledProtocols = versions & ~static_cast<DWORD>(SP_PROT_TLS1_3_CLIENT);
    status = get(&old);
  }
  return status;
}

/// Return true if this Windows has TLS 1.2. Windows 7 is the first one.
bool has_modern_tls() {
  static const bool result = [] {
    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof version;
    // The function can give a smaller version, but not one below 6.2.
    if (security_functions() == nullptr || !CertificateApi::get().has_chains || !GetVersionExW(&version) ||
        version.dwMajorVersion < 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion < 1)) {
      return false;
    }
    CredHandle credentials;
    if (acquire(credentials, nullptr, SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS, false) != SEC_E_OK) {
      return false;
    }
    security_functions()->FreeCredentialsHandle(&credentials);
    return true;
  }();
  return result;
}

/// Return a message for an error of Windows.
std::string status_text(SECURITY_STATUS status) {
  switch (status) {
    case SEC_E_ALGORITHM_MISMATCH:
    case SEC_E_UNSUPPORTED_FUNCTION: return "The host and this computer have no common version or cipher of TLS.";
    case SEC_E_ILLEGAL_MESSAGE:
    case SEC_E_MESSAGE_ALTERED:
    case SEC_E_DECRYPT_FAILURE: return "The host refused TLS, or its answer is not correct.";
    case SEC_E_CERT_UNKNOWN:
    case SEC_E_UNKNOWN_CREDENTIALS:
    case SEC_E_NO_CREDENTIALS: return "Windows cannot use your certificate.";
    default: {
      char text[80];
      std::snprintf(text, sizeof text, "Windows reports the TLS error 0x%08lX.", static_cast<unsigned long>(status));
      return text;
    }
  }
}

/// An access to TLS. Windows keeps the data to continue a session with it.
struct WindowsSession final : TlsSession {
  WindowsSession() = default;
  ~WindowsSession() override {
    if (valid) {
      security_functions()->FreeCredentialsHandle(&credentials);
    }
  }
  WindowsSession(const WindowsSession&) = delete;
  WindowsSession& operator=(const WindowsSession&) = delete;

  CredHandle credentials{};
  bool valid = false;
};

class WindowsEngine final : public TlsEngine {
 public:
  /// Refer to the base class.
  WindowsEngine(const TlsSettings& settings, std::string host)
      : TlsEngine(settings, std::move(host)), api_(*security_functions()) {
    info_.library = "Windows";
  }
  ~WindowsEngine() override {
    if (has_context_) {
      api_.DeleteSecurityContext(&context_);
    }
  }

  void start() override;
  void send(ByteView data) override;
  void close() override;
  std::shared_ptr<TlsSession> session() const override { return session_; }

 protected:
  void step() override;

 private:
  bool negotiate(ByteView input);
  void finish();
  TlsProblem verify(PCCERT_CONTEXT certificate) const;
  bool decrypt();
  void keep_rest(const SecBuffer& buffer);

  const SecurityFunctionTableW& api_;
  std::shared_ptr<WindowsSession> session_;  ///< A context can use it until its end.
  CtxtHandle context_{};
  bool has_context_ = false;
  bool negotiating_ = true;  ///< It is also true while the keys change.
  ULONG request_ = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY | ISC_REQ_EXTENDED_ERROR |
                   ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION;
  SecPkgContext_StreamSizes sizes_{};
};

void WindowsEngine::start() {
  if (auto resumed = std::dynamic_pointer_cast<WindowsSession>(resumed_)) {
    session_ = std::move(resumed);
    negotiate({});
    return;
  }
  const std::string& wanted = settings_.client_certificate;
  PCCERT_CONTEXT certificate = nullptr;
  DWORD flags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_SERVERNAME_CHECK;
  if (wanted != "auto") {
    // Without this flag, Windows selects a certificate for the host.
    flags |= SCH_CRED_NO_DEFAULT_CREDS;
  }
  if (!wanted.empty() && wanted != "auto") {
    CertificateStore(L"MY").find([&](PCCERT_CONTEXT item) {
      if (read_certificate(der_of(item)).fingerprint != wanted) {
        return false;
      }
      certificate = CertificateApi::get().duplicate(item);
      return true;
    });
    if (certificate == nullptr) {
      fail(TlsProblem::Settings, "Your certificate is not in the Windows store. Insert the smart card, or select a "
                                 "different certificate in the settings.");
      return;
    }
  }
  auto session = std::make_shared<WindowsSession>();
  const SECURITY_STATUS status = acquire(session->credentials, certificate, flags, settings_.old_versions);
  if (certificate != nullptr) {
    CertificateApi::get().free_certificate(certificate);
  }
  if (status != SEC_E_OK) {
    fail(TlsProblem::Settings, status_text(status));
    return;
  }
  session->valid = true;
  session_ = std::move(session);
  negotiate({});
}

/// Keep only the bytes that Windows did not use.
/// @param buffer  The buffer that Windows changed.
void WindowsEngine::keep_rest(const SecBuffer& buffer) {
  const std::size_t rest = buffer.BufferType == SECBUFFER_EXTRA ? buffer.cbBuffer : 0;
  input_.erase(input_.begin(), input_.end() - static_cast<std::ptrdiff_t>(rest));
}

/// Do one step of the negotiation.
/// @param input  The bytes from the host.
/// @return True if more bytes in input_ can be used.
bool WindowsEngine::negotiate(ByteView input) {
  Bytes copy(input.begin(), input.end());
  SecBuffer in[2] = {{static_cast<ULONG>(copy.size()), SECBUFFER_TOKEN, copy.data()}, {0, SECBUFFER_EMPTY, nullptr}};
  SecBufferDesc in_list = {SECBUFFER_VERSION, 2, in};
  SecBuffer out[2] = {{0, SECBUFFER_TOKEN, nullptr}, {0, SECBUFFER_ALERT, nullptr}};
  SecBufferDesc out_list = {SECBUFFER_VERSION, 2, out};
  std::wstring host = widen(host_);
  ULONG attributes = 0;
  TimeStamp expires;
  const SECURITY_STATUS status = api_.InitializeSecurityContextW(
      &session_->credentials, has_context_ ? &context_ : nullptr, host.data(), request_, 0, 0, has_context_ ? &in_list : nullptr,
      0, &context_, &out_list, &attributes, &expires);
  for (const SecBuffer& buffer : out) {
    if (buffer.pvBuffer != nullptr) {
      append(output_, {static_cast<const std::uint8_t*>(buffer.pvBuffer), buffer.cbBuffer});
      api_.FreeContextBuffer(buffer.pvBuffer);
    }
  }
  switch (status) {
    case SEC_E_INCOMPLETE_MESSAGE: return false;
    case SEC_I_INCOMPLETE_CREDENTIALS:
      // The host asks for a certificate, and the user has none. Continue
      // without one. The host decides if it accepts that.
      if ((request_ & ISC_REQ_USE_SUPPLIED_CREDS) != 0) {
        break;
      }
      request_ |= ISC_REQ_USE_SUPPLIED_CREDS;
      return true;
    case SEC_I_CONTINUE_NEEDED:
      has_context_ = true;
      keep_rest(in[1]);
      return !input_.empty();
    case SEC_E_OK:
      keep_rest(in[1]);
      negotiating_ = false;
      finish();
      return state_ == State::Open && !input_.empty();
    default: break;
  }
  fail(TlsProblem::Protocol, "The secure connection did not start. " + status_text(status));
  return false;
}

/// Examine the certificate after the negotiation.
void WindowsEngine::finish() {
  PCCERT_CONTEXT certificate = nullptr;
  if (api_.QueryContextAttributesW(&context_, SECPKG_ATTR_STREAM_SIZES, &sizes_) != SEC_E_OK ||
      api_.QueryContextAttributesW(&context_, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &certificate) != SEC_E_OK) {
    fail(TlsProblem::Protocol, "The host did not send a certificate.");
    return;
  }
  const CertificateInfo info = read_certificate(der_of(certificate));
  const bool same = state_ == State::Open && info.fingerprint == info_.certificate.fingerprint;
  info_.certificate = info;
  const bool accepted = same || accept(verify(certificate));
  CertificateApi::get().free_certificate(certificate);
  if (!accepted) {
    return;
  }
  SecPkgContext_ConnectionInfo connection{};
  if (api_.QueryContextAttributesW(&context_, SECPKG_ATTR_CONNECTION_INFO, &connection) == SEC_E_OK) {
    constexpr struct {
      DWORD protocol;
      const char* name;
    } kNames[] = {{SP_PROT_TLS1_3_CLIENT, "TLSv1.3"}, {SP_PROT_TLS1_2_CLIENT, "TLSv1.2"},
                  {SP_PROT_TLS1_1_CLIENT, "TLSv1.1"}, {SP_PROT_TLS1_0_CLIENT, "TLSv1.0"}};
    for (const auto& item : kNames) {
      if (connection.dwProtocol == item.protocol) {
        info_.protocol = item.name;
      }
    }
    info_.cipher = std::to_string(connection.dwCipherStrength) + " bits";
  }
  SecPkgContext_CipherInfo cipher{};
  cipher.dwVersion = SECPKGCONTEXT_CIPHERINFO_V1;
  if (api_.QueryContextAttributesW(&context_, SECPKG_ATTR_CIPHER_INFO, &cipher) == SEC_E_OK) {
    info_.cipher.clear();
    for (const wchar_t* c = cipher.szCipherSuite; *c != 0; ++c) {
      info_.cipher += static_cast<char>(*c);
    }
  }
  state_ = State::Open;
}

/// Find the problem of the certificate of the host.
/// @param certificate  The certificate. Its store has the certificates that
///                     the host sent with it.
TlsProblem WindowsEngine::verify(PCCERT_CONTEXT certificate) const {
  const CertificateApi& api = CertificateApi::get();
  char server[] = szOID_PKIX_KP_SERVER_AUTH;
  LPSTR usages[] = {server};
  CERT_CHAIN_PARA parameters{};
  parameters.cbSize = sizeof parameters;
  parameters.RequestedUsage.dwType = USAGE_MATCH_TYPE_OR;
  parameters.RequestedUsage.Usage = {1, usages};
  PCCERT_CHAIN_CONTEXT chain = nullptr;
  if (!api.get_chain(nullptr, certificate, nullptr, certificate->hCertStore, &parameters, 0, nullptr, &chain)) {
    return TlsProblem::Invalid;
  }
  std::wstring host = widen(host_);
  SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl{};
  ssl.cbSize = sizeof ssl;
  ssl.dwAuthType = AUTHTYPE_SERVER;
  ssl.pwszServerName = host.data();
  CERT_CHAIN_POLICY_PARA policy{};
  policy.cbSize = sizeof policy;
  policy.pvExtraPolicyPara = &ssl;
  CERT_CHAIN_POLICY_STATUS status{};
  status.cbSize = sizeof status;
  const bool done = api.verify_policy(CERT_CHAIN_POLICY_SSL, chain, &policy, &status) != 0;
  const DWORD errors = chain->TrustStatus.dwErrorStatus;
  api.free_chain(chain);
  switch (done ? static_cast<HRESULT>(status.dwError) : TRUST_E_FAIL) {
    case S_OK:
      // The policy must find each of these errors. Examine them again,
      // because an unknown issuer must never pass.
      if ((errors & (CERT_TRUST_IS_UNTRUSTED_ROOT | CERT_TRUST_IS_PARTIAL_CHAIN)) != 0) {
        return TlsProblem::Untrusted;
      }
      return errors == 0 ? TlsProblem::None : TlsProblem::Invalid;
    case CERT_E_EXPIRED: {
      // Windows has one code for the two problems with the time.
      FILETIME now;
      GetSystemTimeAsFileTime(&now);
      return CompareFileTime(&now, &certificate->pCertInfo->NotBefore) < 0 ? TlsProblem::NotYetValid
                                                                         : TlsProblem::Expired;
    }
    case CERT_E_CN_NO_MATCH: return TlsProblem::WrongName;
    case CERT_E_UNTRUSTEDROOT:
    case CERT_E_CHAINING: return TlsProblem::Untrusted;
    case CRYPT_E_REVOKED:
    case CERT_E_REVOKED: return TlsProblem::Revoked;
    default: return TlsProblem::Invalid;
  }
}

/// Decrypt one record.
/// @return True if more bytes in input_ can be used.
bool WindowsEngine::decrypt() {
  SecBuffer buffers[4] = {{static_cast<ULONG>(input_.size()), SECBUFFER_DATA, input_.data()},
                          {0, SECBUFFER_EMPTY, nullptr},
                          {0, SECBUFFER_EMPTY, nullptr},
                          {0, SECBUFFER_EMPTY, nullptr}};
  SecBufferDesc list = {SECBUFFER_VERSION, 4, buffers};
  constexpr std::uint8_t kAlert = 21;
  const bool alert = input_.front() == kAlert;
  const SECURITY_STATUS status = api_.DecryptMessage(&context_, &list, 0, nullptr);
  if (status == SEC_E_INCOMPLETE_MESSAGE) {
    return false;
  }
  if (status != SEC_E_OK && status != SEC_I_RENEGOTIATE && status != SEC_I_CONTEXT_EXPIRED) {
    fail(TlsProblem::Protocol, "The secure connection ended with an error. " + status_text(status));
    return false;
  }
  SecBuffer extra{};
  const std::size_t before = data_.size();
  for (const SecBuffer& buffer : buffers) {
    if (buffer.BufferType == SECBUFFER_DATA && buffer.cbBuffer > 0) {
      append(data_, {static_cast<const std::uint8_t*>(buffer.pvBuffer), buffer.cbBuffer});
    } else if (buffer.BufferType == SECBUFFER_EXTRA) {
      extra = buffer;
    }
  }
  // The decrypted data is in the same memory, thus remove it only now.
  keep_rest(extra);
  // Windows gives a status for the end of the data, but Wine does not.
  if (status == SEC_I_CONTEXT_EXPIRED || (alert && status == SEC_E_OK && data_.size() == before)) {
    state_ = State::Closed;
    return false;
  }
  // The host changes the keys, or TLS 1.3 sends a ticket for the next
  // connection. Windows then needs the next bytes in the negotiation.
  negotiating_ = status == SEC_I_RENEGOTIATE;
  return negotiating_ || !input_.empty();
}

void WindowsEngine::step() {
  bool more = !input_.empty();
  while (more && (state_ == State::Start || state_ == State::Open)) {
    more = negotiating_ ? negotiate(input_) : decrypt();
  }
}

void WindowsEngine::send(ByteView data) {
  while (!data.empty()) {
    const std::size_t size = std::min<std::size_t>(data.size(), sizes_.cbMaximumMessage);
    Bytes record(sizes_.cbHeader + size + sizes_.cbTrailer);
    std::copy_n(data.begin(), size, record.begin() + sizes_.cbHeader);
    std::uint8_t* const start = record.data();
    SecBuffer buffers[4] = {{sizes_.cbHeader, SECBUFFER_STREAM_HEADER, start},
                            {static_cast<ULONG>(size), SECBUFFER_DATA, start + sizes_.cbHeader},
                            {sizes_.cbTrailer, SECBUFFER_STREAM_TRAILER, start + sizes_.cbHeader + size},
                            {0, SECBUFFER_EMPTY, nullptr}};
    SecBufferDesc list = {SECBUFFER_VERSION, 4, buffers};
    if (const SECURITY_STATUS status = api_.EncryptMessage(&context_, 0, &list, 0); status != SEC_E_OK) {
      fail(TlsProblem::Protocol, "The secure connection ended with an error. " + status_text(status));
      return;
    }
    append(output_, {start, buffers[0].cbBuffer + buffers[1].cbBuffer + buffers[2].cbBuffer});
    data = data.subspan(size);
  }
}

void WindowsEngine::close() {
  DWORD type = SCHANNEL_SHUTDOWN;
  SecBuffer buffer = {sizeof type, SECBUFFER_TOKEN, &type};
  SecBufferDesc list = {SECBUFFER_VERSION, 1, &buffer};
  if (api_.ApplyControlToken(&context_, &list) != SEC_E_OK) {
    return;
  }
  SecBuffer out = {0, SECBUFFER_TOKEN, nullptr};
  SecBufferDesc out_list = {SECBUFFER_VERSION, 1, &out};
  ULONG attributes = 0;
  TimeStamp expires;
  api_.InitializeSecurityContextW(&session_->credentials, &context_, nullptr, request_, 0, 0, nullptr, 0, &context_, &out_list,
                                  &attributes, &expires);
  if (out.pvBuffer != nullptr) {
    append(output_, {static_cast<const std::uint8_t*>(out.pvBuffer), out.cbBuffer});
    api_.FreeContextBuffer(out.pvBuffer);
  }
}

}  // namespace

std::unique_ptr<TlsEngine> make_windows_engine(const TlsSettings& settings, const std::string& host) {
  // Windows uses only its own store. mbedTLS can read the files.
  if (!settings.client_file().empty() || !settings.issuer_file.empty() || !has_modern_tls()) {
    return nullptr;
  }
  return std::make_unique<WindowsEngine>(settings, host);
}

}  // namespace openpcomm

#endif
