// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/telnet_vt.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr std::uint8_t kReturn = 0x0d;

}  // namespace

TelnetVt::TelnetVt(Options options, Receiver receiver)
    : options_(std::move(options)), receiver_(std::move(receiver)) {}

void TelnetVt::reset() {
  Telnet::reset();
  next_type_ = 0;
  after_return_ = false;
}

bool TelnetVt::accept_local(std::uint8_t opt) const {
  return opt == option::kTerminalType || opt == option::kWindowSize || opt == option::kSuppressGoAhead ||
         opt == option::kBinary || opt == option::kNewEnviron;
}

bool TelnetVt::accept_remote(std::uint8_t opt) const {
  return opt == option::kEcho || opt == option::kSuppressGoAhead || opt == option::kBinary;
}

/// Remove the NUL that Telnet puts after a carriage return.
void TelnetVt::on_data(ByteView data) {
  if (remote_enabled(option::kBinary)) {
    after_return_ = false;
    receiver_(data);
    return;
  }
  Bytes text;
  text.reserve(data.size());
  for (const std::uint8_t byte : data) {
    if (byte != 0 || !after_return_) {
      text.push_back(byte);
    }
    after_return_ = byte == kReturn;
  }
  receiver_(text);
}

void TelnetVt::send(ByteView text) { send_with_nul(text, false); }

/// Send bytes, and put a NUL after a carriage return.
/// @param before_line_feed  True if CR LF also gets the NUL.
void TelnetVt::send_with_nul(ByteView text, bool before_line_feed) {
  if (local_enabled(option::kBinary)) {
    send_data(text);
    return;
  }
  Bytes out;
  out.reserve(text.size() + 1);
  for (std::size_t i = 0; i < text.size(); ++i) {
    out.push_back(text[i]);
    if (text[i] == kReturn && (before_line_feed || i + 1 == text.size() || text[i + 1] != '\n')) {
      out.push_back(0);
    }
  }
  send_data(out);
}

void TelnetVt::resize(ScreenSize size) {
  if (size != options_.size) {
    options_.size = size;
    if (local_enabled(option::kWindowSize)) {
      send_size();
    }
  }
}

void TelnetVt::on_option_changed(std::uint8_t opt) {
  if (opt == option::kWindowSize && local_enabled(opt)) {
    send_size();
  }
}

/// Send the number of columns and rows (RFC 1073).
void TelnetVt::send_size() {
  Bytes data;
  for (const int value : {options_.size.columns, options_.size.rows}) {
    data.push_back(static_cast<std::uint8_t>(value >> 8));
    data.push_back(static_cast<std::uint8_t>(value));
  }
  send_subnegotiation(option::kWindowSize, data);
}

/// Return the next name. The last name goes out two times to show the end
/// of the list. Then the list starts again (RFC 1091).
std::string TelnetVt::next_terminal_type() {
  const auto& names = options_.terminal_types;
  const std::string name = names[std::min(next_type_, names.size() - 1)];
  next_type_ = next_type_ == names.size() ? 0 : next_type_ + 1;
  return name;
}

}  // namespace openpcomm
