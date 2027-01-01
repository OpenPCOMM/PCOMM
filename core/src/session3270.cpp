// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session3270.h"

#include <algorithm>

namespace openpcomm {

namespace {

/// Make the protocol settings from the session settings.
Tn3270e::Options protocol_options(const Session3270::Options& options) {
  Tn3270e::Options out;
  out.terminal_type = Session3270::terminal_type(options.terminal.alternate, options.terminal.extended);
  out.lu_names = options.lu_names;
  out.tn3270e = options.tn3270e;
  out.functions = options.functions;
  out.express_application = options.express_application;
  return out;
}

}  // namespace

std::string Session3270::terminal_type(ScreenSize size, bool extended) {
  for (int model = 2; model <= 5; ++model) {
    if (model_size(model) == size) {
      return "IBM-3279-" + std::to_string(model) + (extended ? "-E" : "");
    }
  }
  return "IBM-DYNAMIC";
}

Session3270::Session3270(Options options)
    : options_(std::move(options)),
      terminal_(options_.terminal),
      telnet_(protocol_options(options_), *this) {}

void Session3270::on_connected() {
  telnet_.reset();
  terminal_.reset();
  terminal_.set_inhibit(Inhibit::None);
  TextSession::on_connected();
  send_permitted_ = true;
}

void Session3270::on_disconnected() {
  TextSession::on_disconnected();
  terminal_.set_inhibit(Inhibit::NotConnected);
}

OperatorInfo Session3270::info() const {
  using Mode = Tn3270e::Mode;
  OperatorInfo out = TextSession::info();
  if (!is_connected()) {
    return out;
  }
  out.inhibit = text_mode() ? Inhibit::None : terminal_.inhibit();
  if (out.inhibit == Inhibit::None && must_wait()) {
    out.inhibit = Inhibit::Wait;
  }
  out.insert = terminal_.insert_mode();
  out.lu_name = telnet_.lu_name();
  out.enhanced = telnet_.local_enabled(option::kTn3270e);
  switch (telnet_.mode()) {
    case Mode::Nvt: out.owner = OperatorInfo::Owner::Text; break;
    case Mode::Tn3270:
    case Mode::Bound: out.owner = OperatorInfo::Owner::Application; break;
    case Mode::Sscp: out.owner = OperatorInfo::Owner::ControlPoint; break;
    case Mode::Unbound: break;
  }
  return out;
}

bool Session3270::must_wait() const {
  return !text_mode() && (terminal_.inhibit() == Inhibit::Wait || !send_permitted_);
}

// ---------------------------------------------------------------------------
// The keyboard

void Session3270::point(int position) {
  if (!text_shown()) {
    terminal_.point(position);
  }
}

const FieldScreen* Session3270::fields() const {
  return text_shown() || text_mode() ? nullptr : &terminal_.active_screen();
}

FieldScreen* Session3270::editable_screen() {
  // The positions of a partition are not the ones of the display.
  const bool ready = is_connected() && !text_shown() && !text_mode() && !terminal_.has_partitions() &&
                     info().inhibit == Inhibit::None;
  return ready ? &terminal_.active_screen() : nullptr;
}

void Session3270::do_key(Key key) {
  if (!is_connected()) {
    return;
  }
  if (key == Key::Attention) {
    telnet_.send_attention();
  } else if (text_mode()) {
    text_key(key);
  } else if (key == Key::SysReq && telnet_.send_sysreq()) {
    const bool text = telnet_.mode() == Tn3270e::Mode::Sscp;
    terminal_.set_text_mode(text);
    terminal_.set_inhibit(Inhibit::None);
    send_permitted_ = true;
  } else {
    terminal_.key(key);
    send_records();
  }
}

void Session3270::do_type(char32_t character) {
  if (!is_connected()) {
    return;
  }
  if (text_mode()) {
    text_type(character);
  } else {
    terminal_.type(character);
  }
}

bool Session3270::attach(FileTransfer& transfer) {
  auto* const screen_transfer = dynamic_cast<ScreenTransfer*>(&transfer);
  if (screen_transfer == nullptr || !is_connected() || text_mode() || text_shown()) {
    return false;
  }
  terminal_.set_transfer(screen_transfer);
  terminal_.key(Key::Reset);
  type_command(screen_transfer->command(), screen_transfer->clears_screen());
  return true;
}

/// Send the records that a key or a command made.
void Session3270::send_records() {
  while (const auto record = terminal_.take_output()) {
    hide_passwords(terminal_.active_screen());
    telnet_.send(*record);
  }
}

// ---------------------------------------------------------------------------
// Data from the host

CommandResult Session3270::on_3270(ByteView record) {
  show_terminal();
  const CommandResult result = terminal_.receive(record);
  send_records();
  return result;
}

void Session3270::on_sscp(ByteView text) {
  show_terminal();
  terminal_.receive_text(text);
}

void Session3270::on_mode_changed() {
  if (telnet_.in_3270() || telnet_.mode() == Tn3270e::Mode::Unbound) {
    show_terminal();
  }
}

void Session3270::on_bind(const BindImage& bind) {
  send_permitted_ = true;
  if (bind.has_sizes) {
    const ScreenSize alternate = bind.has_alternate ? ScreenSize{bind.alternate_rows, bind.alternate_columns}
                                                    : options_.terminal.alternate;
    terminal_.set_sizes({bind.default_rows, bind.default_columns}, alternate);
  } else {
    terminal_.set_sizes({}, options_.terminal.alternate);
  }
  terminal_.set_inhibit(Inhibit::None);
}

void Session3270::on_unbind() {
  terminal_.set_sizes({}, options_.terminal.alternate);
  terminal_.set_inhibit(Inhibit::None);
  send_permitted_ = true;
}

bool Session3270::on_bid() {
  send_permitted_ = false;
  return true;
}

}  // namespace openpcomm
