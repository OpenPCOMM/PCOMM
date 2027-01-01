// SPDX-License-Identifier: AGPL-3.0-only
#include "start_tls.h"

namespace openpcomm {

namespace {

// The code in a START_TLS subnegotiation: the next byte is TLS.
constexpr std::uint8_t kFollows = 1;

}  // namespace

void StartTls::on_option(std::uint8_t verb, std::uint8_t opt) {
  if (opt != option::kStartTls) {
    return;
  }
  Telnet::on_option(verb, opt);
  if (verb == tn::kDont && result_ == Result::Waiting) {
    result_ = Result::Refused;
  }
}

void StartTls::on_option_changed(std::uint8_t opt) {
  if (local_enabled(opt)) {
    send_subnegotiation(opt, Bytes{kFollows});
  }
}

void StartTls::on_subnegotiation(std::uint8_t opt, ByteView data) {
  if (opt == option::kStartTls && local_enabled(opt) && !data.empty() && data[0] == kFollows) {
    result_ = Result::Ready;
  }
}

}  // namespace openpcomm
