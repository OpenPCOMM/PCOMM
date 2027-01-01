// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/telnet.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

// The codes in the TERMINAL-TYPE and NEW-ENVIRON subnegotiations.
constexpr std::uint8_t kIs = 0, kSend = 1, kInfo = 2;
constexpr std::uint8_t kVar = 0, kValue = 1, kEsc = 2, kUserVar = 3;

// A subnegotiation that is longer than this is an error of the host.
constexpr std::size_t kMaxSubdata = 65536;

/// Add a NEW-ENVIRON name or value to a message, with the escape codes.
void append_environment_text(Bytes& out, const std::string& text) {
  for (const char c : text) {
    const auto byte = static_cast<std::uint8_t>(c);
    if (byte <= kUserVar) {
      out.push_back(kEsc);
    }
    out.push_back(byte);
  }
}

}  // namespace

void Telnet::reset() {
  local_.fill(State::No);
  remote_.fill(State::No);
  parse_ = Parse::Data;
  subdata_.clear();
  output_.clear();
  secrets_.clear();
  timing_marks_ = 0;
  tls_refused_ = false;
}

Bytes Telnet::take_output() { return std::exchange(output_, {}); }

void Telnet::receive(ByteView data) {
  Bytes text;
  // Give the collected data to the derived class before each command.
  const auto flush = [&] {
    if (!text.empty()) {
      on_data(text);
      text.clear();
    }
  };
  for (const std::uint8_t byte : data) {
    switch (parse_) {
      case Parse::Data:
        if (byte == tn::kIac) {
          parse_ = Parse::Iac;
        } else {
          text.push_back(byte);
        }
        break;
      case Parse::Iac:
        parse_ = Parse::Data;
        if (byte == tn::kIac) {
          text.push_back(byte);
        } else if (byte == tn::kEor) {
          flush();
          on_record_end();
        } else if (byte == tn::kSb) {
          parse_ = Parse::SubOption;
        } else if (byte >= tn::kWill) {
          verb_ = byte;
          parse_ = Parse::Option;
        } else {
          flush();
          on_command(byte);
        }
        break;
      case Parse::Option:
        parse_ = Parse::Data;
        flush();
        on_option(verb_, byte);
        break;
      case Parse::SubOption:
        suboption_ = byte;
        subdata_.clear();
        parse_ = Parse::SubData;
        break;
      case Parse::SubData:
        if (byte == tn::kIac) {
          parse_ = Parse::SubIac;
        } else if (subdata_.size() < kMaxSubdata) {
          subdata_.push_back(byte);
        }
        break;
      case Parse::SubIac:
        if (byte == tn::kIac) {
          subdata_.push_back(byte);
          parse_ = Parse::SubData;
        } else {
          // SE is the correct end. Another command also ends the data.
          parse_ = Parse::Data;
          flush();
          on_suboption();
        }
        break;
    }
  }
  flush();
}

void Telnet::send_command(std::uint8_t command) {
  output_.push_back(tn::kIac);
  output_.push_back(command);
}

void Telnet::send_option(std::uint8_t verb, std::uint8_t opt) {
  send_command(verb);
  output_.push_back(opt);
}

void Telnet::send_timing_mark() {
  ++timing_marks_;
  send_option(tn::kDo, option::kTimingMark);
}

void Telnet::send_data(ByteView data) {
  for (const std::uint8_t byte : data) {
    output_.push_back(byte);
    if (byte == tn::kIac) {
      output_.push_back(byte);
    }
  }
}

void Telnet::send_record(ByteView data) {
  send_data(data);
  send_command(tn::kEor);
}

void Telnet::send_subnegotiation(std::uint8_t opt, ByteView data) {
  send_option(tn::kSb, opt);
  send_data(data);
  send_command(tn::kSe);
}

/// Start a change of an option from this side.
/// @param state   The state of the option on the side that changes.
/// @param opt     The option.
/// @param enable  True to start the option.
/// @param on      The verb that starts the option: WILL or DO.
/// @param off     The verb that stops the option: WONT or DONT.
void Telnet::request(State& state, std::uint8_t opt, bool enable, std::uint8_t on, std::uint8_t off) {
  if (enable && state == State::No) {
    state = State::WantYes;
    send_option(on, opt);
  } else if (!enable && state == State::Yes) {
    state = State::WantNo;
    send_option(off, opt);
    on_option_changed(opt);
  }
}

void Telnet::request_local(std::uint8_t opt, bool enable) {
  request(local_[opt], opt, enable, tn::kWill, tn::kWont);
}

void Telnet::request_remote(std::uint8_t opt, bool enable) {
  request(remote_[opt], opt, enable, tn::kDo, tn::kDont);
}

/// Use an option command from the host. Answer only if the state changes.
/// @param state   The state of the option on the side that changes.
/// @param opt     The option.
/// @param enable  True for WILL and DO. False for WONT and DONT.
/// @param accept  True if this program can use the option.
/// @param on      The verb for a positive answer.
/// @param off     The verb for a negative answer.
void Telnet::on_offer(State& state, std::uint8_t opt, bool enable, bool accept, std::uint8_t on,
                      std::uint8_t off) {
  const State before = state;
  if (enable) {
    switch (before) {
      case State::No:
        if (accept) {
          state = State::Yes;
          send_option(on, opt);
        } else {
          send_option(off, opt);
        }
        break;
      case State::WantYes: state = State::Yes; break;
      // The host must not answer WONT with WILL. Stop the option.
      case State::WantNo: state = State::No; break;
      case State::Yes: break;
    }
  } else {
    state = State::No;
    if (before == State::Yes) {
      send_option(off, opt);
    }
  }
  if ((before == State::Yes) != (state == State::Yes)) {
    on_option_changed(opt);
  }
}

/// Use WILL, WONT, DO or DONT from the host.
void Telnet::on_option(std::uint8_t verb, std::uint8_t opt) {
  const bool enable = verb == tn::kWill || verb == tn::kDo;
  const bool local = verb == tn::kDo || verb == tn::kDont;
  if (opt == option::kTimingMark) {
    // A timing mark is not a state. Each DO gets one WILL (RFC 860).
    if (verb == tn::kDo) {
      send_option(tn::kWill, opt);
    } else if (!local && timing_marks_ > 0) {
      --timing_marks_;
    }
    return;
  }
  if (verb == tn::kDo && opt == option::kStartTls && !accept_local(opt)) {
    tls_refused_ = true;
  }
  if (local) {
    on_offer(local_[opt], opt, enable, accept_local(opt), tn::kWill, tn::kWont);
  } else {
    on_offer(remote_[opt], opt, enable, accept_remote(opt), tn::kDo, tn::kDont);
  }
}

/// Use a complete subnegotiation.
void Telnet::on_suboption() {
  if (suboption_ == option::kTerminalType) {
    if (!subdata_.empty() && subdata_[0] == kSend && local_enabled(suboption_)) {
      const std::string name = next_terminal_type();
      Bytes answer{kIs};
      answer.insert(answer.end(), name.begin(), name.end());
      send_subnegotiation(suboption_, answer);
      on_option_changed(suboption_);
    } else if (remote_enabled(suboption_)) {
      on_subnegotiation(suboption_, subdata_);
    }
  } else if (suboption_ == option::kNewEnviron) {
    if (!subdata_.empty() && subdata_[0] == kSend && local_enabled(suboption_)) {
      send_environment(ByteView(subdata_).subspan(1));
    }
  } else {
    on_subnegotiation(suboption_, subdata_);
  }
}

/// Answer a NEW-ENVIRON request.
/// @param request  The list of names that the host asks for. An empty list,
///                 or a type without a name, asks for all variables.
void Telnet::send_environment(ByteView request) {
  std::vector<EnvironmentVariable> wanted;
  for (std::size_t i = 0; i < request.size(); ++i) {
    if (request[i] == kVar || request[i] == kUserVar) {
      wanted.push_back({{}, {}, request[i] == kUserVar});
    } else if (!wanted.empty()) {
      if (request[i] == kEsc && i + 1 < request.size()) {
        ++i;
      }
      wanted.back().name.push_back(static_cast<char>(request[i]));
    }
  }
  on_environment_request(wanted);
  send_variables(kIs, wanted);
}

void Telnet::send_environment_change() {
  if (local_enabled(option::kNewEnviron)) {
    send_variables(kInfo, {});
  }
}

/// Send the variables.
/// @param command  IS for an answer, or INFO for a change.
/// @param wanted   The names to send. An empty list is for all variables.
void Telnet::send_variables(std::uint8_t command, const std::vector<EnvironmentVariable>& wanted) {
  const auto is_wanted = [&](const EnvironmentVariable& variable) {
    return wanted.empty() || std::ranges::any_of(wanted, [&](const EnvironmentVariable& item) {
             return item.user_defined == variable.user_defined &&
                    (item.name.empty() || item.name == variable.name);
           });
  };
  Bytes answer{command};
  for (const EnvironmentVariable& variable : environment_) {
    if (is_wanted(variable)) {
      answer.push_back(variable.user_defined ? kUserVar : kVar);
      append_environment_text(answer, variable.name);
      answer.push_back(kValue);
      const std::size_t start = answer.size();
      append_environment_text(answer, variable.value);
      if (variable.secret && answer.size() > start) {
        // The form on the line has each X'FF' two times.
        Bytes& secret = secrets_.emplace_back();
        for (std::size_t i = start; i < answer.size(); ++i) {
          secret.insert(secret.end(), answer[i] == tn::kIac ? 2 : 1, answer[i]);
        }
      }
    }
  }
  send_subnegotiation(option::kNewEnviron, answer);
}

}  // namespace openpcomm
