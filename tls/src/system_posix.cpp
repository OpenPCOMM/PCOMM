// SPDX-License-Identifier: AGPL-3.0-only
// The certificates of a system other than Windows.
#ifndef _WIN32

#include <mbedtls/platform_util.h>
#include <mbedtls/x509_crt.h>

#include <ctime>

#include "openpcomm/kerberos.h"
#include "tls_engine.h"

#ifdef MBEDTLS_PLATFORM_GMTIME_R_ALT
/// Change a time to its date for mbedTLS. Refer to openpcomm_crypto_config.h.
extern "C" tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* time, tm* date) { return gmtime_r(time, date); }
#endif

namespace openpcomm {

std::vector<Bytes> system_issuers() {
  // The usual places on Debian, Red Hat and Alpine.
  constexpr const char* kFiles[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                    "/etc/ssl/cert.pem"};
  std::vector<Bytes> out;
  mbedtls_x509_crt list;
  mbedtls_x509_crt_init(&list);
  for (const char* file : kFiles) {
    if (mbedtls_x509_crt_parse_file(&list, file) >= 0) {
      for (const mbedtls_x509_crt* item = &list; item != nullptr && item->raw.p != nullptr; item = item->next) {
        out.emplace_back(item->raw.p, item->raw.p + item->raw.len);
      }
      break;
    }
  }
  mbedtls_x509_crt_free(&list);
  return out;
}

std::FILE* open_file(const std::string& path) { return std::fopen(path.c_str(), "rb"); }

KerberosTicket kerberos_ticket(const std::string&, const std::string&) {
  return {{}, "This program uses Kerberos only on Windows."};
}

std::vector<ClientCertificate> client_certificates() { return {}; }

}  // namespace openpcomm

#endif
