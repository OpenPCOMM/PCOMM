// SPDX-License-Identifier: AGPL-3.0-only
// The records are in RFC 1205, section 3, and RFC 4777, sections 10 and 11.
// The SNA messages are in the public manuals SA21-9247, section 2, and
// SC30-3533, chapter 13.
#include <algorithm>

#include "openpcomm/codepage.h"
#include "openpcomm/sna_gateway.h"
#include "request_codes.h"

namespace openpcomm::sna {

namespace {

constexpr std::size_t kHeaderSize = 10;
constexpr int kRecordType = 0x12a0, kStartup = 0x9000, kPrinterData = 0x0101, kPrinterAnswer = 0x0102;
constexpr std::uint8_t kPrint = 1;

// The commands of the 5250 data stream.
constexpr std::uint8_t kEscape = 0x04, kClearUnit = 0x40, kWriteErrorCode = 0x21;
// The control point can show this number of characters on the error line.
constexpr std::size_t kMessageLength = 78;

// The signals between a 5250 device and its host.
constexpr std::uint32_t kMessageLightOn = 0x00000001, kMessageLightOff = 0x00000005, kAttention = 0x00010001,
                        kHelp = 0x00020000;

/// Add text in EBCDIC with blanks at the end.
/// @param out     The list that changes.
/// @param text    The text in ASCII.
/// @param length  The length of the field.
void append_field(Bytes& out, const std::string& text, std::size_t length) {
  for (std::size_t i = 0; i < length; ++i) {
    const char32_t character = i < text.size() ? static_cast<unsigned char>(text[i]) : U' ';
    out.push_back(CodePage::find(37)->from_unicode(character).value_or(0x40));
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// The negotiation

void Gateway5250::start() {
  Gateway::start();
  given_ = 0;
  request_remote(option::kTerminalType, true);
}

void Gateway5250::on_option_changed(std::uint8_t opt) {
  if (opt == option::kTerminalType && remote_enabled(opt)) {
    send_subnegotiation(opt, Bytes{1});  // SEND
  }
}

void Gateway5250::on_subnegotiation(std::uint8_t opt, ByteView data) {
  if (opt != option::kTerminalType || data.empty() || unit_.user() == this) {
    return;
  }
  const std::string name(data.begin() + 1, data.end());
  printer_ = name.starts_with("IBM-3812") || name.starts_with("IBM-5553");
  for (const std::uint8_t both : {option::kEndOfRecord, option::kBinary}) {
    request_remote(both, true);
    request_local(both, true);
  }
  send_startup();
  connect();
}

/// Tell the session that its device is ready, and the name of the unit.
void Gateway5250::send_startup() {
  Bytes record;
  append16(record, 0);
  append16(record, kRecordType);
  append16(record, kStartup);
  append(record, Bytes{0x05, 0x60, 0x06, 0x00, 0x20, 0xc0, 0x00, 0x3d, 0x00, 0x00});
  append_field(record, "I902", 4);
  append_field(record, "SNA", 8);
  append_field(record, unit_name(), 10);
  record[1] = static_cast<std::uint8_t>(record.size());
  send_record(record);
}

// ---------------------------------------------------------------------------
// From the session to the host

/// Answer the chains that the session has.
/// @param cause  The cause of an error in the last one.
void Gateway5250::answer_given(std::uint32_t cause) {
  if (given_ != 0 && unit_.session() != nullptr) {
    unit_.session()->answer(given_, cause);
    std::erase_if(open_, [this](int id) { return id <= given_; });
  }
  given_ = 0;
}

void Gateway5250::on_record(ByteView record) {
  if (record.size() < kHeaderSize || read16(record, 2) != kRecordType) {
    return;
  }
  const std::size_t start = std::min(record.size(), std::size_t{6} + record[6]);
  const ByteView data = record.subspan(start);
  const std::uint8_t flags = record[7];
  // The requests to the control point need no session with an application.
  if (flags & record_flag::kSystemRequest) {
    unit_.send_control_text(data);
    return;
  }
  if (flags & record_flag::kTestRequest) {
    unit_.send_service(code::kRequestTest, Bytes(6));
    return;
  }
  HalfSession* const session = unit_.session();
  if (session == nullptr) {
    return;
  }
  if (read16(record, 4) == kPrinterAnswer) {
    // The answers of a printer come in the order of the records.
    if (!open_.empty()) {
      given_ = open_.front();
      answer_given();
      if (session->may_send()) {
        // The host gave the turn, but a printer has nothing to send.
        session->send_status(code::kPrinterCannotSend);
      }
    }
  } else if (flags & record_flag::kError) {
    answer_given(data.size() >= 4 ? read32(data, 0) : kInvalidParameter);
  } else if (flags & record_flag::kAttention) {
    session->signal(kAttention);
  } else if (flags & record_flag::kHelp) {
    session->signal(kHelp | (data.size() >= 2 ? static_cast<std::uint32_t>(read16(data, 0)) : 0));
  } else {
    answer_given();
    if (static_cast<Opcode5250>(record[9]) == Opcode5250::CancelInvite) {
      session->send_status(code::kNoOperation);
    } else {
      session->send(data);
    }
  }
}

// ---------------------------------------------------------------------------
// From the host to the session

/// Send a record to the session.
/// @param type    The type of the record.
/// @param opcode  The operation.
/// @param data    The data after the header.
void Gateway5250::send_typed(int type, Opcode5250 opcode, ByteView data) {
  Bytes record;
  append16(record, static_cast<int>(kHeaderSize + data.size()));
  append16(record, kRecordType);
  append16(record, type);
  append(record, Bytes{0x04, 0x00, 0x00, static_cast<std::uint8_t>(opcode)});
  append(record, data);
  send_record(record);
}

bool Gateway5250::accepts(LuType type) const { return type == (printer_ ? LuType::Printer5250 : LuType::Display5250); }

void Gateway5250::on_control_text(ByteView text) {
  // The message goes on the error line, until the user resets the keyboard.
  Bytes data{kEscape, kWriteErrorCode};
  append(data, text.first(std::min(text.size(), kMessageLength)));
  send_display(Opcode5250::Output, data);
}

void Gateway5250::on_bind(ByteView) {
  open_.clear();
  given_ = 0;
}

void Gateway5250::on_unbind(std::uint8_t) {
  open_.clear();
  given_ = 0;
  if (!printer_) {
    send_display(Opcode5250::MessageLightOff);
    send_display(Opcode5250::Output, Bytes{kEscape, kClearUnit});
  }
}

void Gateway5250::on_chain(const Chain& chain) {
  open_.push_back(chain.id);
  if (printer_) {
    send_typed(kPrinterData, static_cast<Opcode5250>(kPrint), chain.data);
  } else {
    send_display(chain.may_send ? Opcode5250::PutGet : Opcode5250::Output, chain.data);
  }
}

bool Gateway5250::on_signal(std::uint32_t signal) {
  if (signal == kMessageLightOn || signal == kMessageLightOff) {
    send_display(signal == kMessageLightOn ? Opcode5250::MessageLightOn : Opcode5250::MessageLightOff);
    return true;
  }
  if (signal == HalfSession::kWantsTurn && !printer_ && unit_.session()->may_send()) {
    // The session stops its read command, then it gives the turn back.
    send_display(Opcode5250::CancelInvite);
    return true;
  }
  return false;
}

void Gateway5250::update() {
  if (printer_) {
    return;  // A printer answers each record.
  }
  // The session tells an error immediately. Thus the chains that it got
  // before this call are good, if there is no answer.
  answer_given();
  given_ = open_.empty() ? 0 : open_.back();
}

}  // namespace openpcomm::sna
