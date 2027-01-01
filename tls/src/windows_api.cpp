// SPDX-License-Identifier: AGPL-3.0-only
// The certificates and the random numbers of Windows.
#ifdef _WIN32

#include "windows_api.h"

#include <mbedtls/platform.h>
#include <mbedtls/platform_util.h>

#include <fcntl.h>
#include <io.h>

#include <cstdint>
#include <cstdio>
#include <ctime>

#include "tls_engine.h"

namespace openpcomm {

const CertificateApi& CertificateApi::get() {
  static const CertificateApi api = [] {
    CertificateApi out{};
    const Library library("crypt32.dll");
    out.has_stores = library.get(out.open_store, "CertOpenStore") && library.get(out.close_store, "CertCloseStore") &&
                     library.get(out.enumerate, "CertEnumCertificatesInStore") &&
                     library.get(out.free_certificate, "CertFreeCertificateContext") &&
                     library.get(out.duplicate, "CertDuplicateCertificateContext") &&
                     library.get(out.get_property, "CertGetCertificateContextProperty");
    out.has_chains = out.has_stores && library.get(out.get_chain, "CertGetCertificateChain") &&
                     library.get(out.free_chain, "CertFreeCertificateChain") &&
                     library.get(out.verify_policy, "CertVerifyCertificateChainPolicy");
    return out;
  }();
  return api;
}

const SecurityFunctionTableW* security_functions() {
  static const SecurityFunctionTableW* const table = []() -> const SecurityFunctionTableW* {
    INIT_SECURITY_INTERFACE_W init = nullptr;
    return Library("secur32.dll").get(init, "InitSecurityInterfaceW") ? init() : nullptr;
  }();
  return table;
}

std::wstring widen(const std::string& text) { return {text.begin(), text.end()}; }

CertificateStore::CertificateStore(const wchar_t* name) {
  const CertificateApi& api = CertificateApi::get();
  if (api.has_stores) {
    handle_ = api.open_store(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                             CERT_SYSTEM_STORE_CURRENT_USER | CERT_STORE_READONLY_FLAG | CERT_STORE_OPEN_EXISTING_FLAG,
                             name);
  }
}

CertificateStore::~CertificateStore() {
  if (handle_ != nullptr) {
    CertificateApi::get().close_store(handle_, 0);
  }
}

std::FILE* open_file(const std::string& path) {
  // Windows 95 has no files with wide characters.
  const int size = static_cast<int>(path.size());
  const int length = GetVersion() < 0x80000000
                         ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), size, nullptr, 0)
                         : 0;
  if (length == 0) {
    return std::fopen(path.c_str(), "rb");
  }
  std::wstring wide(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.data(), size, wide.data(), length);
  const HANDLE file = CreateFileW(wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  return file == INVALID_HANDLE_VALUE
             ? nullptr
             : _fdopen(_open_osfhandle(reinterpret_cast<std::intptr_t>(file), _O_RDONLY | _O_BINARY), "rb");
}

std::vector<Bytes> system_issuers() {
  std::vector<Bytes> out;
  CertificateStore(L"ROOT").find([&out](PCCERT_CONTEXT item) {
    const ByteView der = der_of(item);
    out.emplace_back(der.begin(), der.end());
    return false;
  });
  return out;
}

std::vector<ClientCertificate> client_certificates() {
  std::vector<ClientCertificate> out;
  CertificateStore(L"MY").find([&out](PCCERT_CONTEXT item) {
    DWORD size = 0;
    if (CertificateApi::get().get_property(item, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &size)) {
      const CertificateInfo info = read_certificate(der_of(item));
      if (!info.fingerprint.empty()) {
        out.push_back({info.subject, info.issuer, info.valid_to, info.fingerprint});
      }
    }
    return false;
  });
  return out;
}

}  // namespace openpcomm

/// Get random numbers for mbedTLS. Windows before 2000 has only the second
/// function. Windows 95 has none without Internet Explorer 3.02.
/// The parameters are in the documentation of mbedTLS.
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, size_t* estimate_bits,
                                            unsigned char* output, size_t output_size) {
  if (flags != PSA_DRIVER_GET_ENTROPY_FLAGS_NONE) {
    return PSA_ERROR_NOT_SUPPORTED;
  }
  const openpcomm::Library library("advapi32.dll");
  const auto size = static_cast<DWORD>(output_size);
  *estimate_bits = output_size * 8;
  // The name of RtlGenRandom in the DLL.
  BOOLEAN(WINAPI * generate)(PVOID, ULONG) = nullptr;
  if (library.get(generate, "SystemFunction036") && generate(output, size)) {
    return 0;
  }
  decltype(&::CryptAcquireContextA) acquire = nullptr;
  decltype(&::CryptGenRandom) random = nullptr;
  decltype(&::CryptReleaseContext) release = nullptr;
  HCRYPTPROV provider = 0;
  bool done = false;
  if (library.get(acquire, "CryptAcquireContextA") && library.get(random, "CryptGenRandom") &&
      library.get(release, "CryptReleaseContext") &&
      acquire(&provider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
    done = random(provider, size, output) != 0;
    release(provider, 0);
  }
  return done ? 0 : PSA_ERROR_INSUFFICIENT_ENTROPY;
}

/// Change a time to a date for mbedTLS. The C library of Windows keeps one
/// result for each thread.
/// @param time    The time.
/// @param result  The structure for the date.
/// @return The result, or nullptr if there is an error.
extern "C" struct tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* time, struct tm* result) {
  const struct tm* value = std::gmtime(time);
  if (value == nullptr) {
    return nullptr;
  }
  *result = *value;
  return result;
}

#endif
