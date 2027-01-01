// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/tn3270e.h"

#include <algorithm>

namespace openpcomm {

namespace {

// The codes in the TN3270E subnegotiation (RFC 2355, section 7).
constexpr std::uint8_t kAssociate = 0, kConnect = 1, kDeviceType = 2, kFunctions = 3, kIs = 4, kReason = 5, kReject = 6,
                       kRequest = 7, kSend = 8;

// The data types in the header (RFC 2355, section 8.1).
constexpr std::uint8_t kData3270 = 0, kDataScs = 1, kResponse = 2, kBindImage = 3, kUnbind = 4, kDataNvt = 5, kDataSscp = 7,
                       kPrintEndOfJob = 8, kBid = 9;

constexpr std::size_t kHeaderSize = 5;
constexpr std::uint8_t kAlwaysResponse = 2;
constexpr std::uint8_t kSendData = 1;  // The request flag of contention resolution.
constexpr std::uint8_t kPositive = 0, kNegative = 1;

// A record that is longer than this is an error of the host.
constexpr std::size_t kMaxRecord = 1 << 20;

/// Return the text for a reason code of DEVICE-TYPE REJECT.
std::string reason_text(std::uint8_t code) {
  static constexpr const char* kTexts[] = {
      "The printer is for a different display session.",
      "A different user has this LU.",
      "The host cannot connect this printer to this display session.",
      "The host does not know this LU name.",
      "The host does not permit this screen size.",
      "This LU is not for this type of session.",
      "The host refused the LU for an unknown cause.",
      "The host does not let you select an LU.",
  };
  return code < std::size(kTexts) ? kTexts[code] : "The host refused the LU.";
}

/// Read the sizes and the application name from a BIND.
/// @param data  The BIND, from its first byte (X'31').
BindImage parse_bind(ByteView data) {
  constexpr std::size_t kDefaultRows = 20, kSizeType = 24, kNameLength = 27;
  BindImage bind;
  if (data.size() <= kSizeType || data[0] != 0x31) {
    return bind;
  }
  switch (data[kSizeType]) {
    case 0x00:
    case 0x02: bind.has_sizes = true; break;
    case 0x03:
      bind.has_sizes = true;
      bind.has_alternate = false;
      break;
    case 0x7e:
    case 0x7f: {
      bind.has_sizes = true;
      bind.default_rows = data[kDefaultRows];
      bind.default_columns = data[kDefaultRows + 1];
      const std::size_t alternate = data[kSizeType] == 0x7f ? kDefaultRows + 2 : kDefaultRows;
      bind.alternate_rows = data[alternate];
      bind.alternate_columns = data[alternate + 1];
      break;
    }
    default: break;
  }
  if (data.size() > kNameLength && data.size() > kNameLength + data[kNameLength]) {
    const ByteView name = data.subspan(kNameLength + 1, data[kNameLength]);
    bind.application.assign(name.begin(), name.end());
  }
  return bind;
}

}  // namespace

Tn3270e::Functions Tn3270e::default_functions() {
  Functions list;
  list.set(BindImageFunction).set(Responses).set(SysReq).set(ContentionResolution);
  return list;
}

Tn3270e::Functions Tn3270e::printer_functions() {
  Functions list;
  list.set(BindImageFunction).set(DataStreamControl).set(Responses).set(ScsControlCodes).set(SysReq);
  return list;
}

Tn3270e::Tn3270e(Options options, Tn3270Receiver& receiver) : options_(std::move(options)), receiver_(receiver) {
  reset();
}

void Tn3270e::reset() {
  Telnet::reset();
  mode_ = Mode::Nvt;
  record_.clear();
  functions_.reset();
  negotiated_ = refused_ = terminal_type_sent_ = bound_ = host_ends_jobs_ = false;
  lu_index_ = 0;
  sequence_ = 0;
  lu_name_.clear();
  reject_reason_.clear();
  make_environment();
}

/// Make the variables for express logon.
void Tn3270e::make_environment() {
  std::vector<EnvironmentVariable> list;
  if (!options_.express_application.empty()) {
    list.push_back({"IBMELF", "YES", true});
    list.push_back({"IBMAPPLID", options_.express_application, true});
  }
  set_environment(std::move(list));
}

void Tn3270e::set_express_application(const std::string& application) {
  if (application != options_.express_application) {
    options_.express_application = application;
    make_environment();
    send_environment_change();
  }
}

bool Tn3270e::accept_local(std::uint8_t opt) const {
  switch (opt) {
    case option::kBinary:
    case option::kEndOfRecord:
    case option::kTerminalType:
    case option::kSuppressGoAhead:
    case option::kNewEnviron: return true;
    case option::kTn3270e: return options_.tn3270e && !refused_;
    default: return false;
  }
}

bool Tn3270e::accept_remote(std::uint8_t opt) const {
  switch (opt) {
    case option::kBinary:
    case option::kEndOfRecord:
    case option::kEcho:
    case option::kSuppressGoAhead: return true;
    default: return false;
  }
}

std::string Tn3270e::next_terminal_type() {
  terminal_type_sent_ = true;
  if (options_.lu_names.empty()) {
    return options_.terminal_type;
  }
  // The host asks again if it refuses an LU. The last name repeats to tell
  // the host that the list is complete (RFC 1091).
  const std::size_t index = std::min(lu_index_, options_.lu_names.size() - 1);
  ++lu_index_;
  lu_name_ = options_.lu_names[index];
  return options_.terminal_type + "@" + lu_name_;
}

void Tn3270e::set_mode(Mode mode) {
  if (mode_ != mode) {
    mode_ = mode;
    receiver_.on_mode_changed();
  }
}

void Tn3270e::on_option_changed(std::uint8_t opt) {
  if (opt == option::kTn3270e) {
    // Each start and stop of TN3270E is a new negotiation.
    negotiated_ = bound_ = false;
    functions_.reset();
    record_.clear();
    sequence_ = 0;
    if (local_enabled(opt)) {
      lu_index_ = 0;
      return;
    }
  }
  if (local_enabled(option::kTn3270e)) {
    return;
  }
  const bool ready = terminal_type_sent_ && local_enabled(option::kBinary) && remote_enabled(option::kBinary) &&
                     local_enabled(option::kEndOfRecord) && remote_enabled(option::kEndOfRecord);
  set_mode(ready ? Mode::Tn3270 : Mode::Nvt);
}

void Tn3270e::on_data(ByteView data) {
  const bool enhanced = local_enabled(option::kTn3270e);
  if (!enhanced && mode_ == Mode::Nvt) {
    receiver_.on_nvt(data);
  } else if (record_.size() < kMaxRecord) {
    append(record_, data);
  }
}

void Tn3270e::on_record_end() {
  if (local_enabled(option::kTn3270e)) {
    on_enhanced_record();
  } else if (mode_ == Mode::Tn3270 && !record_.empty()) {
    if (options_.printer) {
      on_printer_record();
    } else {
      receiver_.on_3270(record_);
    }
  }
  record_.clear();
}

/// Use a record of a TN3270 printer session, and send the status (RFC 1646).
void Tn3270e::on_printer_record() {
  constexpr std::uint8_t kDeviceEnd = 0x02, kUnitCheck = 0x04, kCommandRejected = 0x20, kOperationCheck = 0x01;
  // X'00' is not a 3270 command. It is before the data of an LU 1 session.
  const CommandResult result = record_[0] == 0 ? receiver_.on_scs(ByteView(record_).subspan(1)) : receiver_.on_3270(record_);
  Bytes status{0x01, 0x6c, 0xd9, kDeviceEnd, 0x00};
  if (result == CommandResult::BadCommand || result == CommandResult::BadAddress) {
    status[3] = kUnitCheck;
    status[4] = result == CommandResult::BadCommand ? kCommandRejected : kOperationCheck;
  }
  send_record(status);
}

void Tn3270e::on_command(std::uint8_t command) {
  if (options_.printer && command == tn::kAbortOutput && !local_enabled(option::kTn3270e)) {
    host_ends_jobs_ = true;
    receiver_.on_end_of_job();
  }
}

void Tn3270e::on_subnegotiation(std::uint8_t opt, ByteView data) {
  if (opt != option::kTn3270e || data.size() < 2 || !local_enabled(opt)) {
    return;
  }
  if (data[0] == kSend && data[1] == kDeviceType) {
    request_device();
  } else if (data[0] == kDeviceType) {
    on_device_type(data.subspan(1));
  } else if (data[0] == kFunctions) {
    on_functions(data.subspan(1));
  }
}

/// Ask for the terminal type and, if there is one, for the next LU name.
void Tn3270e::request_device() {
  // TN3270E has no 3279 types. The Query Reply tells the host about color.
  std::string type = options_.terminal_type;
  if (type.starts_with("IBM-3279")) {
    type.replace(0, 8, "IBM-3278");
  }
  Bytes message{kDeviceType, kRequest};
  message.insert(message.end(), type.begin(), type.end());
  if (!options_.display_lu.empty()) {
    message.push_back(kAssociate);
    message.insert(message.end(), options_.display_lu.begin(), options_.display_lu.end());
  } else if (lu_index_ < options_.lu_names.size()) {
    const std::string& name = options_.lu_names[lu_index_];
    message.push_back(kConnect);
    message.insert(message.end(), name.begin(), name.end());
  }
  send_subnegotiation(option::kTn3270e, message);
}

/// Use the answer of the host to a device request.
/// @param data  The bytes after DEVICE-TYPE.
void Tn3270e::on_device_type(ByteView data) {
  if (data[0] == kIs) {
    const auto connect = std::ranges::find(data, kConnect);
    if (connect != data.end()) {
      lu_name_.assign(connect + 1, data.end());
    }
    send_functions(kRequest, options_.functions);
  } else if (data[0] == kReject) {
    reject_reason_ = reason_text(data.size() > 2 && data[1] == kReason ? data[2] : 0xff);
    ++lu_index_;
    if (lu_index_ < options_.lu_names.size()) {
      request_device();
    } else {
      // There are no more names. Use TN3270 and send the names again there.
      refused_ = true;
      lu_index_ = 0;
      request_local(option::kTn3270e, false);
    }
  }
}

/// Send a list of functions.
/// @param verb       REQUEST or IS.
/// @param functions  The functions in the list.
void Tn3270e::send_functions(std::uint8_t verb, Functions functions) {
  Bytes message{kFunctions, verb};
  for (std::uint8_t i = 0; i < FunctionCount; ++i) {
    if (functions[i]) {
      message.push_back(i);
    }
  }
  functions_ = functions;
  send_subnegotiation(option::kTn3270e, message);
}

/// Use a list of functions from the host.
/// @param data  The bytes after FUNCTIONS.
void Tn3270e::on_functions(ByteView data) {
  Functions list;
  bool known = true;
  for (const std::uint8_t code : data.subspan(1)) {
    if (code < FunctionCount) {
      list.set(code);
    } else {
      known = false;
    }
  }
  const Functions common = list & options_.functions;
  known = known && common == list;
  if (data[0] == kRequest) {
    // Accept a list that has only functions of this side. Else ask for the
    // functions that the two sides have.
    send_functions(known ? kIs : kRequest, common);
    if (!known) {
      return;
    }
  } else if (data[0] == kIs) {
    functions_ = common;
  } else {
    return;
  }
  negotiated_ = true;
  set_mode(Mode::Unbound);
}

/// Use a record that has a TN3270E header.
void Tn3270e::on_enhanced_record() {
  if (!negotiated_ || record_.size() < kHeaderSize) {
    return;
  }
  const ByteView header = ByteView(record_).first(kHeaderSize);
  const ByteView data = ByteView(record_).subspan(kHeaderSize);
  const bool bind_needed = functions_[BindImageFunction];
  switch (header[0]) {
    case kData3270:
    case kDataScs: {
      if (bind_needed && !bound_) {
        return;
      }
      set_mode(Mode::Bound);
      const auto use = [&] { return header[0] == kDataScs ? receiver_.on_scs(data) : receiver_.on_3270(data); };
      respond(header, data.empty() ? CommandResult::Done : use());
      if (functions_[ContentionResolution]) {
        receiver_.on_send_permission((header[1] & kSendData) != 0);
      }
      break;
    }
    case kBindImage:
      if (bind_needed) {
        bound_ = true;
        receiver_.on_bind(parse_bind(data));
        set_mode(Mode::Bound);
      }
      break;
    case kUnbind:
      if (bind_needed) {
        bound_ = false;
        receiver_.on_unbind();
        set_mode(Mode::Unbound);
      }
      break;
    case kPrintEndOfJob:
      receiver_.on_end_of_job();
      respond(header, CommandResult::Done);
      break;
    case kDataNvt:
      // The next 3270 record sets the mode again.
      set_mode(Mode::Nvt);
      receiver_.on_nvt(data);
      break;
    case kDataSscp:
      set_mode(Mode::Sscp);
      receiver_.on_sscp(data);
      break;
    case kBid:
      if (functions_[ContentionResolution]) {
        respond(header, receiver_.on_bid() ? CommandResult::Done : CommandResult::BadCommand);
      }
      break;
    default: break;
  }
}

/// Send the response that a record asks for.
/// @param header  The header of the record.
/// @param result  The result of the record.
void Tn3270e::respond(ByteView header, CommandResult result) {
  if (!functions_[Responses] || header[2] == 0) {
    return;
  }
  const int sequence = read16(header, 3);
  if (result == CommandResult::BadCommand || result == CommandResult::BadAddress) {
    const std::uint8_t cause = result == CommandResult::BadCommand ? 0 : 2;
    send_enhanced(kResponse, kNegative, sequence, Bytes{cause});
  } else if (header[2] == kAlwaysResponse && result == CommandResult::Done) {
    // The reply data of a read command is its own positive response.
    send_enhanced(kResponse, kPositive, sequence, Bytes{0});
  }
}

/// Send a record with a TN3270E header.
void Tn3270e::send_enhanced(std::uint8_t type, std::uint8_t response, int sequence, ByteView data) {
  Bytes record{type, 0, response};
  append16(record, sequence);
  append(record, data);
  send_record(record);
}

void Tn3270e::send(ByteView record) {
  if (mode_ == Mode::Tn3270) {
    send_record(record);
  } else if (mode_ == Mode::Sscp) {
    send_enhanced(kDataSscp, 0, 0, record);
  } else if (mode_ == Mode::Bound) {
    send_data_record(kData3270, record);
  }
}

void Tn3270e::send_scs(ByteView record) {
  if (mode_ == Mode::Tn3270) {
    Bytes data{0};
    append(data, record);
    send_record(data);
  } else if (mode_ == Mode::Bound) {
    send_data_record(kDataScs, record);
  }
}

/// Send data for the application in a TN3270E session.
void Tn3270e::send_data_record(std::uint8_t type, ByteView record) {
  send_enhanced(type, 0, sequence_, record);
  if (functions_[Responses]) {
    sequence_ = (sequence_ + 1) & 0x7fff;
  }
}

void Tn3270e::send_text(ByteView text) {
  if (local_enabled(option::kTn3270e)) {
    send_enhanced(kDataNvt, 0, 0, text);
  } else {
    send_data(text);
  }
}

void Tn3270e::send_attention() {
  send_command(local_enabled(option::kTn3270e) ? tn::kInterrupt : tn::kBreak);
}

bool Tn3270e::send_sysreq() {
  if (!functions_[SysReq]) {
    return false;
  }
  send_command(tn::kAbortOutput);
  // The host accepts data for the control point after the first key. The
  // second key goes back to the application.
  set_mode(mode_ == Mode::Sscp && bound_ ? Mode::Bound : Mode::Sscp);
  return true;
}

}  // namespace openpcomm
