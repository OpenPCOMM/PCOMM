// SPDX-License-Identifier: AGPL-3.0-only
// The start of TLS in a Telnet connection (the START_TLS option).
#pragma once

#include "openpcomm/telnet.h"

namespace openpcomm {

/// The Telnet negotiation before TLS. It has only the START_TLS option. Data
/// and other options at this time have no security, thus the class ignores
/// them. The usual Telnet negotiation starts again after the start of TLS.
class StartTls : public Telnet {
 public:
  enum class Result : std::uint8_t {
    Waiting,
    Ready,    ///< The next bytes of the two sides are TLS.
    Refused,  ///< The host does not want TLS.
  };

  StartTls() { request_local(option::kStartTls, true); }
  /// Return the condition of the negotiation.
  Result result() const { return result_; }

 protected:
  bool accept_local(std::uint8_t opt) const override { return opt == option::kStartTls; }
  bool accept_remote(std::uint8_t) const override { return false; }
  void on_data(ByteView) override {}
  void on_option(std::uint8_t verb, std::uint8_t opt) override;
  void on_option_changed(std::uint8_t opt) override;
  void on_subnegotiation(std::uint8_t opt, ByteView data) override;
  std::string next_terminal_type() override { return {}; }

 private:
  Result result_ = Result::Waiting;
};

}  // namespace openpcomm
