// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/tn5250e.h"

#include <algorithm>
#include <map>
#include <utility>

#include "openpcomm/codepage.h"

namespace openpcomm {

namespace {

// The record header (RFC 1205, section 3).
constexpr int kRecordType = 0x12a0;
constexpr std::size_t kHeaderLengthAt = 6, kMinHeader = 10;
constexpr std::uint8_t kVariableHeader = 4;

// The second part of the header for other types of records (RFC 4777,
// sections 10 and 11).
constexpr int kStartup = 0x8000, kPrinterIn = 0x0101, kPrinterOut = 0x0102;
constexpr std::uint8_t kLastOfChain = 0x08, kFirstOfChain = 0x10, kPrint = 1;

constexpr const char* kPrinterType = "IBM-3812-1";
constexpr const char* kDoubleBytePrinterType = "IBM-5553-B01";
const std::string kSeedName = "IBMRSEED", kDeviceName = "DEVNAME", kSendResponse = "IBMSENDCONFREC";

// A record that is longer than this is an error of the host.
constexpr std::size_t kMaxRecord = 1 << 20;
// The largest Kerberos ticket (RFC 4777, section 6).
constexpr std::size_t kMaxTicket = 16384;

/// Return the keyboard type that an IBM i host uses for a code page.
std::string keyboard_type(int code_page) {
  static const std::map<int, std::string> types = {
      {273, "AGB"}, {277, "DMB"}, {278, "FNB"},  {280, "ITB"}, {284, "SPB"}, {285, "UKB"}, {297, "FAB"},
      {500, "BLI"}, {870, "PLB"}, {871, "ICB"},  {875, "GNB"}, {1025, "RUB"}, {1026, "TKB"},
      {930, "KAB"}, {1390, "KAB"}, {939, "JPB"},  {1399, "JPB"}, {933, "KOB"}, {1364, "KOB"}, {935, "RCB"},
      {1388, "RCB"}, {937, "TAB"},
  };
  // The code pages 1140 to 1149 are the same with the euro sign.
  static constexpr int kWithEuro[] = {37, 273, 277, 278, 280, 284, 285, 297, 500, 871};
  if (code_page >= 1140 && code_page <= 1149) {
    code_page = kWithEuro[code_page - 1140];
  }
  const auto found = types.find(code_page);
  return found == types.end() ? "USB" : found->second;
}

/// Return the letter of a language with two-byte characters, from RFC 4777,
/// section 8.
/// @return 0 if the code page has only one-byte characters.
char double_byte_language(int code_page) {
  const CodePage* const page = CodePage::find(code_page);
  if (page == nullptr || page->double_byte() == nullptr) {
    return 0;
  }
  switch (keyboard_type(code_page)[0]) {
    case 'K': return code_page == 930 || code_page == 1390 ? 'J' : 'K';
    case 'R': return 'S';
    case 'T': return 'C';
    default: return 'J';
  }
}

/// Change EBCDIC to ASCII and remove the blanks at the end.
std::string from_ebcdic(ByteView data) {
  std::string out;
  for (const std::uint8_t byte : data) {
    const char32_t character = CodePage::find(37)->to_unicode(byte);
    if (byte < 0x40 || character >= 0x80) {
      break;
    }
    out.push_back(static_cast<char>(character));
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

/// Replace each = character of the device names.
std::vector<std::string> expand_names(const std::vector<std::string>& names) {
  static const std::string kDigits = "123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::vector<std::string> out;
  for (const std::string& name : names) {
    const std::size_t place = name.find('=');
    if (place == std::string::npos) {
      out.push_back(to_upper(name));
      continue;
    }
    for (const char digit : kDigits) {
      std::string item = name;
      item[place] = digit;
      out.push_back(to_upper(item));
    }
  }
  return out;
}

}  // namespace

bool StartupResponse::success() const { return code == "I901" || code == "I902" || code == "I906"; }

std::string StartupResponse::message(bool kerberos) const {
  static const std::map<std::string, std::string> texts = {
      {"I901", "The session started, but the host device has fewer functions."},
      {"I902", "The session started."},
      {"I904", "The release of the host is not compatible."},
      {"I906", "The host does not permit an automatic sign-on. Use the sign-on screen."},
      {"0001", "The automatic sign-on failed because of a system error."},
      {"0002", "The host does not know the user name."},
      {"0003", "The user profile is disabled."},
      {"0004", "The password is not correct."},
      {"0005", "The password is too old. Change it on the host."},
      {"0006", "The host cannot use this old password. Change it on the host."},
      {"0008", "The password is not correct. One more error disables the user profile."},
      {"2702", "The host does not have a description for this device."},
      {"2703", "The host does not have a description for the controller."},
      {"2777", "The device description is damaged."},
      {"8901", "The device is not varied on."},
      {"8902", "The device is not available. A different session can have it."},
      {"8903", "The device is not correct for this type of session."},
      {"8906", "The host could not start the session."},
      {"8907", "The session failed."},
      {"8910", "The controller is not correct for this type of session."},
      {"8916", "The host found no device that agrees with the request."},
      {"8917", "You do not have authority for the device."},
      {"8918", "The host canceled the job."},
      {"8920", "The device description is damaged in part."},
      {"8921", "There was a communication error."},
      {"8922", "The host received a negative response."},
      {"8923", "The start record was not correct."},
      {"8925", "The host could not make the device."},
      {"8928", "The host could not change the device."},
      {"8929", "The host could not vary the device on or off."},
      {"8930", "The message queue does not exist."},
      {"8934", "The host received a start record for a System/36."},
      {"8935", "The host refused the session."},
      {"8936", "The host refused the session for a security cause."},
      {"8937", "The host refused the automatic sign-on."},
      {"8940", "The automatic configuration failed, or the host does not permit it."},
  };
  // RFC 4777, section 11, for the sign-on with Kerberos.
  static const std::map<std::string, std::string> kerberos_texts = {
      {"0001", "The user profile is disabled."},
      {"0002", "The Kerberos name is for a system user profile."},
      {"0003", "The identity mapping (EIM) of the host has a configuration error."},
      {"0004", "The identity mapping (EIM) of the host does not have your Kerberos name."},
      {"0005", "The identity mapping (EIM) of the host has more than one user profile for your Kerberos name."},
      {"0006", "The host does not have the user profile for your Kerberos name."},
      {"1000", "The host does not have Kerberos."},
      {"2000", "The Kerberos name is not correct."},
      {"6000", "The signature of the Kerberos ticket is not correct."},
      {"7000", "The host has no Kerberos credentials."},
      {"9000", "The host refused the Kerberos ticket."},
      {"A000", "The Kerberos credentials of the host are not correct."},
      {"B000", "The Kerberos ticket is too old."},
      {"D000", "Kerberos failed on the host for an unknown cause."},
  };
  if (const auto found = kerberos_texts.find(code); kerberos && found != kerberos_texts.end()) {
    return found->second;
  }
  const auto found = texts.find(code);
  return found == texts.end() ? "The host sent the response code " + code + "." : found->second;
}

Tn5250e::Tn5250e(Options options, Tn5250Receiver& receiver)
    : options_(std::move(options)), receiver_(receiver), names_(expand_names(options_.device_names)) {
  reset();
}

void Tn5250e::reset() {
  Telnet::reset();
  name_index_ = 0;
  name_sent_ = false;
  device_name_.clear();
  server_seed_ = {};
  record_.clear();
}

bool Tn5250e::accept_local(std::uint8_t opt) const {
  switch (opt) {
    case option::kBinary:
    case option::kEndOfRecord:
    case option::kTerminalType:
    case option::kSuppressGoAhead:
    case option::kNewEnviron: return true;
    default: return false;
  }
}

bool Tn5250e::accept_remote(std::uint8_t opt) const {
  switch (opt) {
    case option::kBinary:
    case option::kEndOfRecord:
    case option::kEcho:
    case option::kSuppressGoAhead: return true;
    default: return false;
  }
}

std::string Tn5250e::next_terminal_type() {
  if (!options_.printer) {
    return options_.terminal_type;
  }
  // With Host Print Transform, the host makes the data for the model. It then
  // wants the type of the one-byte printer.
  const bool double_byte = double_byte_language(options_.code_page) != 0 && !options_.printer->transform.value_or(false);
  return double_byte ? kDoubleBytePrinterType : kPrinterType;
}

void Tn5250e::set_password(const std::string& password) {
  if (options_.sign_on) {
    options_.sign_on->password = password;
  }
  sign_on_refused_ = false;
}

// ---------------------------------------------------------------------------
// The environment variables

/// Add the user name and a password that only this host can read.
void Tn5250e::add_password(std::vector<EnvironmentVariable>& out) const {
  const SignOn& sign_on = *options_.sign_on;
  const SignOnSeeds seeds = {server_seed_, options_.seed()};
  const Bytes substitute = sign_on.method == SignOn::Method::Des
                               ? des_password_substitute(sign_on.user, sign_on.password, seeds)
                               : sha_password_substitute(sign_on.user, sign_on.password, seeds);
  out.push_back({"USER", to_upper(sign_on.user), false});
  // Without a number from the host, a different program could use the
  // substitute again. Then the user types the password on the screen.
  if (server_seed_ != Block8{} && !substitute.empty()) {
    out.push_back({kSeedName, std::string(seeds.client.begin(), seeds.client.end()), true});
    out.push_back({"IBMSUBSPW", std::string(substitute.begin(), substitute.end()), true, true});
  }
}

/// Add the sign-on: a password or a Kerberos ticket (RFC 4777, sections 5
/// and 6), and the first program.
void Tn5250e::add_sign_on(std::vector<EnvironmentVariable>& out) const {
  const SignOn& sign_on = *options_.sign_on;
  if (sign_on.method == SignOn::Method::Kerberos) {
    const std::string ticket = sign_on.ticket ? sign_on.ticket() : std::string();
    if (ticket.empty() || ticket.size() > kMaxTicket) {
      return;
    }
    out.push_back({"IBMTICKET", ticket, true, true});
  } else if (!sign_on.password.empty()) {
    add_password(out);
  } else {
    return;  // Without a password, the host shows its sign-on screen.
  }
  const auto add = [&out](const char* name, const std::string& value) {
    if (!value.empty()) {
      out.push_back({name, to_upper(value), true});
    }
  };
  add("IBMCURLIB", sign_on.current_library);
  add("IBMIMENU", sign_on.initial_menu);
  add("IBMPROGRAM", sign_on.initial_program);
}

/// Add the properties of the printer.
void Tn5250e::add_printer(std::vector<EnvironmentVariable>& out) const {
  const PrinterDevice& printer = *options_.printer;
  const auto text = [&out](const char* name, const std::string& value) {
    if (!value.empty()) {
      out.push_back({name, value, true});
    }
  };
  const auto number = [&out](const char* name, std::optional<std::uint8_t> value) {
    if (value) {
      out.push_back({name, std::string(1, static_cast<char>(*value)), true});
    }
  };
  text("IBMMSGQNAME", printer.message_queue);
  text("IBMMSGQLIB", printer.message_library);
  if (printer.transform) {
    text("IBMTRANSFORM", *printer.transform ? "1" : "0");
  }
  text("IBMMFRTYPMDL", printer.model);
  text("IBMFONT", printer.font);
  text("IBMFORMFEED", printer.form_feed == 0 ? "" : std::string(1, printer.form_feed));
  number("IBMPPRSRC1", printer.paper_source1);
  number("IBMPPRSRC2", printer.paper_source2);
  number("IBMENVELOPE", printer.envelope);
  if (const char language = double_byte_language(options_.code_page)) {
    text("IBMIGCFEAT", std::string("2424") + language + '0');
  }
  if (printer.ascii899) {
    text("IBMASCII899", *printer.ascii899 ? "1" : "0");
  }
  text("IBMWSCSTNAME", printer.custom_object);
  text("IBMWSCSTLIB", printer.custom_library);
}

/// Make the list of variables for the next answer.
void Tn5250e::make_environment() {
  std::vector<EnvironmentVariable> list;
  if (options_.sign_on && !sign_on_refused_) {
    add_sign_on(list);
  }
  if (!names_.empty()) {
    device_name_ = names_[name_index_];
    list.push_back({kDeviceName, device_name_, true});
  }
  if (options_.printer) {
    add_printer(list);
  } else {
    const CodePage* page = CodePage::find(options_.code_page);
    list.push_back({"KBDTYPE", keyboard_type(options_.code_page), true});
    // A code page with two-byte characters has a different number for its
    // one-byte characters.
    const bool double_byte = page != nullptr && page->double_byte() != nullptr;
    list.push_back({"CODEPAGE", std::to_string(double_byte ? page->charset_id() & 0xffff : options_.code_page), true});
    if (page != nullptr) {
      list.push_back({"CHARSET", std::to_string(page->charset_id() >> 16), true});
    }
    if (!options_.associated_printer.empty()) {
      list.push_back({"IBMASSOCPRT", to_upper(options_.associated_printer), true});
    }
  }
  list.push_back({kSendResponse, "YES", true});
  set_environment(std::move(list));
}

void Tn5250e::on_environment_request(std::vector<EnvironmentVariable>& wanted) {
  // The client in RFC 4777, section 10.3, asks for the answer of the host
  // also when the host wants only a new name.
  if (wanted.size() == 1 && wanted.front().name == kDeviceName) {
    wanted.push_back({kSendResponse, "", true});
  }
  for (EnvironmentVariable& item : wanted) {
    if (item.name.size() == kSeedName.size() + server_seed_.size() && item.name.starts_with(kSeedName)) {
      std::copy(item.name.begin() + static_cast<std::ptrdiff_t>(kSeedName.size()), item.name.end(),
                server_seed_.begin());
      item.name = kSeedName;
    } else if (item.name == kDeviceName && name_sent_ && name_index_ + 1 < names_.size()) {
      // The host asks again, because the device is in use. The same name
      // two times makes the host close the connection.
      ++name_index_;
    }
  }
  make_environment();
  name_sent_ = true;
}

// ---------------------------------------------------------------------------
// Records

void Tn5250e::on_data(ByteView data) {
  if (!in_records()) {
    receiver_.on_text(data);
  } else if (record_.size() + data.size() <= kMaxRecord) {
    append(record_, data);
  }
}

void Tn5250e::on_record_end() {
  const Bytes record = std::exchange(record_, {});
  if (record.size() < kMinHeader || read16(record, 2) != kRecordType) {
    return;
  }
  const int type = read16(record, 4);
  const std::size_t header_end = kHeaderLengthAt + record[kHeaderLengthAt];
  if (type & kStartup) {
    on_startup_record(record);
  } else if (header_end > record.size()) {
    return;
  } else if (type == kPrinterIn) {
    on_print_record(record, header_end);
  } else {
    Record5250 out;
    out.flags = record[8];
    out.opcode = static_cast<Opcode5250>(record[9]);
    out.data.assign(record.begin() + static_cast<std::ptrdiff_t>(header_end), record.end());
    receiver_.on_5250(out);
  }
}

/// Read the answer to the request for a device.
void Tn5250e::on_startup_record(ByteView record) {
  constexpr std::size_t kCode = 16, kSystem = 20, kDevice = 28, kEnd = 38;
  if (record.size() < kEnd) {
    return;
  }
  StartupResponse response;
  response.code = from_ebcdic(record.subspan(kCode, kSystem - kCode));
  response.system = from_ebcdic(record.subspan(kSystem, kDevice - kSystem));
  response.device = from_ebcdic(record.subspan(kDevice, kEnd - kDevice));
  if (response.success() && !response.device.empty()) {
    device_name_ = response.device;
  }
  // The program must not try a wrong password again. The host disables the
  // user after some errors.
  sign_on_refused_ = sign_on_refused_ || response.code.starts_with("000") || response.code == "8937";
  receiver_.on_startup(response);
}

/// Use a print record, and tell the host that it is complete.
void Tn5250e::on_print_record(ByteView record, std::size_t header_end) {
  const ByteView data = record.subspan(header_end);
  // The record after a job has no data, or only the byte 0. A Clear request
  // also ends the job.
  const bool is_print = record[9] == kPrint;
  const bool empty = std::ranges::all_of(data, [](std::uint8_t byte) { return byte == 0; });
  const bool last = !is_print || (empty && (record[7] & (kFirstOfChain | kLastOfChain)) == kLastOfChain);
  if (!receiver_.on_print(is_print ? data : ByteView(), last)) {
    return;
  }
  Bytes answer;
  append16(answer, kMinHeader);
  append16(answer, kRecordType);
  append16(answer, kPrinterOut);
  append(answer, Bytes{kVariableHeader, 0, 0, kPrint});
  send_record(answer);
}

void Tn5250e::send(const Record5250& record) {
  Bytes out;
  append16(out, static_cast<int>(kMinHeader + record.data.size()));
  append16(out, kRecordType);
  append16(out, 0);
  append(out, Bytes{kVariableHeader, record.flags, 0, static_cast<std::uint8_t>(record.opcode)});
  append(out, record.data);
  send_record(out);
}

}  // namespace openpcomm
