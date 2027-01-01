// SPDX-License-Identifier: AGPL-3.0-only
// Reads certificates.
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <cstdio>

#include "tls_engine.h"

namespace openpcomm {

namespace {

/// Return a name of a certificate as text.
std::string name_text(const mbedtls_x509_name& name) {
  char buffer[1024];
  const int size = mbedtls_x509_dn_gets(buffer, sizeof buffer, &name);
  return size > 0 ? std::string(buffer, static_cast<std::size_t>(size)) : std::string();
}

/// Return a date as text.
std::string date_text(const mbedtls_x509_time& time) {
  char buffer[48];
  std::snprintf(buffer, sizeof buffer, "%04d-%02d-%02d", time.year, time.mon, time.day);
  return buffer;
}

/// Return the names of the hosts in a certificate.
std::string host_names(const mbedtls_x509_crt& certificate) {
  std::string out;
  const auto add = [&out](const std::string& text) { out += (out.empty() ? "" : ", ") + text; };
  for (const mbedtls_x509_sequence* item = &certificate.subject_alt_names; item != nullptr; item = item->next) {
    mbedtls_x509_subject_alternative_name name{};
    if (item->buf.p == nullptr || mbedtls_x509_parse_subject_alt_name(&item->buf, &name) != 0) {
      continue;
    }
    const mbedtls_x509_buf& value = name.san.unstructured_name;
    if (name.type == MBEDTLS_X509_SAN_DNS_NAME) {
      add(std::string(reinterpret_cast<const char*>(value.p), value.len));
    } else if (name.type == MBEDTLS_X509_SAN_IP_ADDRESS && value.len == 4) {
      add(std::to_string(value.p[0]) + "." + std::to_string(value.p[1]) + "." + std::to_string(value.p[2]) + "." +
          std::to_string(value.p[3]));
    }
    mbedtls_x509_free_subject_alt_name(&name);
  }
  return out;
}

}  // namespace

CertificateInfo read_certificate(ByteView der) {
  CertificateInfo out;
  std::uint8_t hash[32];
  std::size_t size = 0;
  mbedtls_x509_crt certificate;
  mbedtls_x509_crt_init(&certificate);
  if (psa_crypto_init() == PSA_SUCCESS && mbedtls_x509_crt_parse_der(&certificate, der.data(), der.size()) == 0 &&
      psa_hash_compute(PSA_ALG_SHA_256, der.data(), der.size(), hash, sizeof hash, &size) == PSA_SUCCESS) {
    out.subject = name_text(certificate.subject);
    out.issuer = name_text(certificate.issuer);
    out.names = host_names(certificate);
    out.valid_from = date_text(certificate.valid_from);
    out.valid_to = date_text(certificate.valid_to);
    for (const std::uint8_t byte : hash) {
      char digits[3];
      std::snprintf(digits, sizeof digits, "%02x", byte);
      out.fingerprint += digits;
    }
  }
  mbedtls_x509_crt_free(&certificate);
  return out;
}

std::string load_file(const std::string& path) {
  // A file with many certificates of issuers has less than 1 MB.
  constexpr std::size_t kMaxSize = 16 << 20;
  std::string out;
  if (std::FILE* file = open_file(path)) {
    char block[4096];
    for (std::size_t size; out.size() < kMaxSize && (size = std::fread(block, 1, sizeof block, file)) > 0;) {
      out.append(block, size);
    }
    std::fclose(file);
  }
  return out;
}

bool key_file_needs_password(const std::string& path) {
  // The two PEM formats for a key with a password have this word.
  return load_file(path).find("ENCRYPTED") != std::string::npos;
}

}  // namespace openpcomm
