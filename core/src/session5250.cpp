// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session5250.h"

namespace openpcomm {

namespace {

/// Make the protocol settings from the session settings.
Tn5250e::Options protocol_options(const Session5250::Options& options) {
  Tn5250e::Options out = options.connection;
  out.terminal_type = options.terminal.model.terminal_type();
  out.code_page = options.terminal.codepage->number();
  return out;
}

}  // namespace

Session5250::Session5250(Options options)
    : terminal_(options.terminal), telnet_(protocol_options(options), *this) {}

void Session5250::on_connected() {
  TextSession::on_connected();
  telnet_.reset();
  terminal_.reset();
}

OperatorInfo Session5250::info() const {
  OperatorInfo out = TextSession::info();
  if (!is_connected()) {
    return out;
  }
  out.lu_name = telnet_.device_name();
  out.enhanced = telnet_.local_enabled(option::kNewEnviron);
  out.owner = text_mode() ? OperatorInfo::Owner::Text : OperatorInfo::Owner::Application;
  out.inhibit = Inhibit::None;
  if (!text_mode()) {
    out.inhibit = terminal_.has_error() ? Inhibit::OperatorError : must_wait() ? Inhibit::Wait : Inhibit::None;
    out.error_code = terminal_.error_code();
    out.insert = terminal_.screen().insert_mode();
    out.message_waiting = terminal_.message_waiting();
    out.system_request = terminal_.in_system_request();
  }
  return out;
}

/// Send the records that a key or a command made.
void Session5250::send_records() {
  while (const auto record = terminal_.take_output()) {
    hide_passwords(terminal_.screen());
    telnet_.send(*record);
  }
}

void Session5250::do_mouse(const MouseEvent& event) {
  if (is_connected() && !text_shown()) {
    terminal_.mouse(event);
    send_records();
  }
}

const FieldScreen* Session5250::fields() const {
  return text_shown() || text_mode() ? nullptr : &terminal_.screen();
}

FieldScreen* Session5250::editable_screen() {
  const bool ready = is_connected() && !text_shown() && !text_mode() && !terminal_.in_system_request() &&
                     info().inhibit == Inhibit::None;
  return ready ? &terminal_.screen() : nullptr;
}

void Session5250::do_key(Key key) {
  if (!is_connected()) {
    return;
  }
  if (text_mode()) {
    text_key(key);
  } else {
    terminal_.key(key);
    send_records();
  }
}

void Session5250::do_type(char32_t character) {
  if (!is_connected()) {
    return;
  }
  if (text_mode()) {
    text_type(character);
  } else {
    terminal_.type(character);
    send_records();
  }
}

void Session5250::on_5250(const Record5250& record) {
  show_terminal();
  terminal_.receive(record);
  send_records();
}

void Session5250::on_startup(const StartupResponse& response) {
  if (!response.success()) {
    const std::string message = response.message(telnet_.uses_kerberos()) + "\r\n";
    show_text(ByteView(reinterpret_cast<const std::uint8_t*>(message.data()), message.size()));
  }
}

}  // namespace openpcomm
