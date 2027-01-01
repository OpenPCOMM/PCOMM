// SPDX-License-Identifier: AGPL-3.0-only
#include "test_host.h"

#include <mbedtls/error.h>
#include <mbedtls/pem.h>
#include <psa/crypto.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace openpcomm::test_host {

namespace {

/// Stop the test if a function of mbedTLS has an error.
/// @return The result.
int check(int result) {
  if (result < 0) {
    char text[160];
    mbedtls_strerror(result, text, sizeof text);
    throw std::runtime_error("mbedTLS: " + std::string(text));
  }
  return result;
}

/// Tell if Wine can examine the signature of a certificate. Wine 9.0 refuses
/// a correct P-256 signature if one of its two numbers has less than 32 bytes.
/// This occurs for approximately 1 of 130 signatures.
/// @param certificate  The certificate, with an ECDSA signature at its end.
/// @return true if the two numbers have 32 bytes, or if this is not Windows.
bool is_usable([[maybe_unused]] const mbedtls_x509_crt& certificate) {
#ifdef _WIN32
  // SEQUENCE { INTEGER r, INTEGER s }, where each length has one byte.
  const unsigned char* number = certificate.private_sig.p + 2;
  for (int i = 0; i < 2; ++i) {
    // A number with its highest bit set has an additional zero byte.
    const int size = number[1];
    if (size - (number[2] == 0 ? 1 : 0) < 32) {
      return false;
    }
    number += 2 + size;
  }
#endif
  return true;
}

}  // namespace

Identity::Identity(const Options& options) : name_("CN=" + options.name + ",O=OpenPCOMM Test") {
  check(psa_crypto_init());
  mbedtls_x509_crt_init(&certificate_);
  mbedtls_pk_init(&key_);
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
  psa_set_key_bits(&attributes, 256);
  psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_ANY_HASH));
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_EXPORT);
  mbedtls_svc_key_id_t id;
  check(psa_generate_key(&attributes, &id));
  check(mbedtls_pk_copy_from_psa(id, &key_));
  psa_destroy_key(id);

  mbedtls_x509write_cert write;
  mbedtls_x509write_crt_init(&write);
  mbedtls_x509write_crt_set_version(&write, MBEDTLS_X509_CRT_VERSION_3);
  const Identity& issuer = options.issuer != nullptr ? *options.issuer : *this;
  check(mbedtls_x509write_crt_set_validity(&write, options.from.c_str(), options.to.c_str()));
  check(mbedtls_x509write_crt_set_subject_name(&write, name_.c_str()));
  check(mbedtls_x509write_crt_set_issuer_name(&write, issuer.name_.c_str()));
  mbedtls_x509write_crt_set_subject_key(&write, &key_);
  mbedtls_x509write_crt_set_issuer_key(&write, &issuer.key_);
  mbedtls_x509write_crt_set_md_alg(&write, MBEDTLS_MD_SHA256);
  check(mbedtls_x509write_crt_set_basic_constraints(&write, options.authority, -1));
  check(mbedtls_x509write_crt_set_subject_key_identifier(&write));
  check(mbedtls_x509write_crt_set_authority_key_identifier(&write));
  std::string name = options.name;
  mbedtls_x509_san_list names{};
  names.node.type = MBEDTLS_X509_SAN_DNS_NAME;
  names.node.san.unstructured_name = {MBEDTLS_ASN1_IA5_STRING, name.size(),
                                      reinterpret_cast<unsigned char*>(name.data())};
  if (!options.authority) {
    check(mbedtls_x509write_crt_set_subject_alternative_name(&write, &names));
  }
  do {
    // A new serial number gives a new signature.
    std::uint8_t serial[8];
    check(psa_generate_random(serial, sizeof serial));
    serial[0] = static_cast<std::uint8_t>((serial[0] & 0x7f) | 1);
    check(mbedtls_x509write_crt_set_serial_raw(&write, serial, sizeof serial));
    std::uint8_t buffer[4096];
    const int size = check(mbedtls_x509write_crt_der(&write, buffer, sizeof buffer));
    mbedtls_x509_crt_free(&certificate_);
    mbedtls_x509_crt_init(&certificate_);
    check(mbedtls_x509_crt_parse_der(&certificate_, buffer + sizeof buffer - size, static_cast<std::size_t>(size)));
  } while (!is_usable(certificate_));
  mbedtls_x509write_crt_free(&write);
}

Identity::~Identity() {
  mbedtls_x509_crt_free(&certificate_);
  mbedtls_pk_free(&key_);
}

std::string Identity::pem() const {
  char buffer[8192];
  std::size_t size = 0;
  check(mbedtls_pem_write_buffer("-----BEGIN CERTIFICATE-----\n", "-----END CERTIFICATE-----\n", certificate_.raw.p,
                                 certificate_.raw.len, reinterpret_cast<unsigned char*>(buffer), sizeof buffer, &size));
  std::string out = buffer;
  check(mbedtls_pk_write_key_pem(&key_, reinterpret_cast<unsigned char*>(buffer), sizeof buffer));
  return out + buffer;
}

Host::Host(const Options& options) {
  mbedtls_ssl_init(&ssl_);
  mbedtls_ssl_config_init(&config_);
  check(mbedtls_ssl_config_defaults(&config_, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT));
  check(mbedtls_ssl_conf_own_cert(&config_, &options.identity->certificate(), &options.identity->key()));
  if (options.client_issuer != nullptr) {
    mbedtls_ssl_conf_ca_chain(&config_, options.client_issuer, nullptr);
    mbedtls_ssl_conf_authmode(&config_, MBEDTLS_SSL_VERIFY_REQUIRED);
  }
  if (!options.tls13) {
    mbedtls_ssl_conf_max_tls_version(&config_, MBEDTLS_SSL_VERSION_TLS1_2);
  }
  if (options.tickets) {
    // The client does not use the tickets, thus their content is not important.
    mbedtls_ssl_conf_session_tickets_cb(
        &config_,
        [](void*, const mbedtls_ssl_session*, unsigned char* start, const unsigned char*, std::size_t* size,
           std::uint32_t* lifetime) {
          *size = 32;
          std::fill_n(start, *size, static_cast<unsigned char>('t'));
          *lifetime = 3600;
          return 0;
        },
        [](void*, mbedtls_ssl_session*, unsigned char*, std::size_t) { return MBEDTLS_ERR_SSL_BAD_INPUT_DATA; }, nullptr);
    mbedtls_ssl_conf_new_session_tickets(&config_, 2);
  }
  check(mbedtls_ssl_setup(&ssl_, &config_));
  mbedtls_ssl_set_bio(
      &ssl_, this,
      [](void* self, const unsigned char* data, std::size_t size) {
        append(static_cast<Host*>(self)->output_, {data, size});
        return static_cast<int>(size);
      },
      [](void* self, unsigned char* data, std::size_t size) {
        Bytes& input = static_cast<Host*>(self)->input_;
        const std::size_t count = std::min(size, input.size());
        std::copy_n(input.begin(), count, data);
        input.erase(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(count));
        return count == 0 ? MBEDTLS_ERR_SSL_WANT_READ : static_cast<int>(count);
      },
      nullptr);
}

Host::~Host() {
  mbedtls_ssl_free(&ssl_);
  mbedtls_ssl_config_free(&config_);
}

void Host::receive(ByteView bytes) {
  append(input_, bytes);
  // An error shows as open() == false or as missing data.
  if (!open_ && mbedtls_ssl_handshake(&ssl_) == 0) {
    open_ = true;
  }
  while (open_) {
    char buffer[16384];
    const int result = mbedtls_ssl_read(&ssl_, reinterpret_cast<unsigned char*>(buffer), sizeof buffer);
    if (result <= 0) {
      break;
    }
    received_.append(buffer, static_cast<std::size_t>(result));
  }
}

void Host::send(const std::string& data) {
  for (std::size_t sent = 0; sent < data.size();) {
    sent += static_cast<std::size_t>(check(mbedtls_ssl_write(
        &ssl_, reinterpret_cast<const unsigned char*>(data.data()) + sent, data.size() - sent)));
  }
}

std::string Host::client_name() const {
  const mbedtls_x509_crt* certificate = mbedtls_ssl_get_peer_cert(&ssl_);
  char buffer[256] = "";
  if (certificate != nullptr) {
    check(mbedtls_x509_dn_gets(buffer, sizeof buffer, &certificate->subject));
  }
  return buffer;
}

void HostLink::open() {
  host_ = std::make_unique<Host>(options_);
  secure_ = !telnet_;
  to_client_.clear();
  set_state(LinkState::Open);
}

Bytes HostLink::poll() {
  if (state() == LinkState::Open) {
    append(to_client_, host_->take_output());
  }
  return std::exchange(to_client_, {});
}

void HostLink::send(std::span<const std::uint8_t> data) {
  if (secure_) {
    host_->receive(data);
    return;
  }
  append(clear_text, data);
  if (!telnet_answer.empty()) {
    append(to_client_, std::exchange(telnet_answer, {}));
    return;
  }
  // The client sent WILL START_TLS. The host answers with DO START_TLS and
  // with the FOLLOWS message.
  const Bytes follows = {255, 250, 46, 1, 255, 240};
  if (std::ranges::search(clear_text, follows).empty()) {
    append(to_client_, Bytes{255, 253, 46});
  } else {
    append(to_client_, follows);
    secure_ = true;
  }
}

}  // namespace openpcomm::test_host
