// SPDX-License-Identifier: AGPL-3.0-only
#include "tls_engine.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace openpcomm {

bool is_certificate_problem(TlsProblem problem) { return problem >= TlsProblem::NotYetValid; }

std::string problem_text(TlsProblem problem, const std::string& host) {
  switch (problem) {
    case TlsProblem::NotYetValid: return "The certificate of the host is not valid yet. Examine the clock of this computer.";
    case TlsProblem::Expired: return "The certificate of the host expired.";
    case TlsProblem::WrongName: return "The certificate is for a different host, not for " + host + ".";
    case TlsProblem::Untrusted: return "This computer does not trust the issuer of the certificate of the host.";
    case TlsProblem::Weak: return "The certificate of the host uses a method that is not safe now.";
    case TlsProblem::Revoked: return "The issuer canceled the certificate of the host.";
    case TlsProblem::Invalid: return "The certificate of the host is not correct.";
    default: return {};
  }
}

void TlsEngine::receive(ByteView bytes) {
  if (bytes.empty() || state_ == State::Failed || state_ == State::Closed) {
    return;
  }
  if (std::exchange(first_, false)) {
    // The first record from the host is a handshake or an alert.
    constexpr std::uint8_t kAlert = 0x15, kHandshake = 0x16;
    if (bytes[0] != kAlert && bytes[0] != kHandshake) {
      fail(TlsProblem::Protocol,
           "The host does not use TLS on this port. Examine the port, or start TLS with Telnet.");
      return;
    }
  }
  append(input_, bytes);
  step();
}

void TlsEngine::fail(TlsProblem problem, std::string error) {
  state_ = State::Failed;
  problem_ = problem;
  error_ = std::move(error);
}

bool TlsEngine::accept(TlsProblem problem) {
  if (problem == TlsProblem::None) {
    return true;
  }
  const auto same = [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; };
  info_.trusted_by_user = !info_.certificate.fingerprint.empty() &&
                          std::ranges::equal(settings_.trusted_certificate, info_.certificate.fingerprint, same);
  if (!info_.trusted_by_user) {
    fail(problem, problem_text(problem, host_));
  }
  return info_.trusted_by_user;
}

}  // namespace openpcomm
