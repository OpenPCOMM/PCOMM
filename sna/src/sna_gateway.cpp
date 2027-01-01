// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_gateway.h"

#include <algorithm>
#include <utility>

#include "openpcomm/tn3270e_codes.h"
#include "request_codes.h"

namespace openpcomm::sna {

namespace {

using namespace tn3270e;

/// Return the sense data for the cause in a negative response.
std::uint32_t sense_of(std::uint8_t cause) {
  switch (cause) {
    case tn3270e::kInterventionRequired: return Sense::kInterventionRequired;
    case kOperationCheck: return Sense::kInvalidParameter;
    case tn3270e::kComponentDisconnected: return Sense::kComponentDisconnected;
    default: return Sense::kNotSupported;
  }
}

}  // namespace

Gateway::~Gateway() { stop(); }

void Gateway::start() {
  stop();
  Telnet::reset();
  record_.clear();
  printer_ = false;
}

void Gateway::stop() {
  open_.clear();
  unit_.set_user(nullptr);
}

bool Gateway::accept_local(std::uint8_t opt) const {
  return opt == option::kBinary || opt == option::kEndOfRecord || opt == option::kSuppressGoAhead;
}

std::string Gateway::unit_name() const {
  const std::string digits = std::to_string(unit_.address() % PathControl3::kFirstUnit);
  return "LU" + std::string(3 - digits.size(), '0') + digits;
}

// ---------------------------------------------------------------------------
// The negotiation

void Gateway3270::start() {
  Gateway::start();
  functions_.reset();
  request_remote(option::kTn3270e, true);
}

bool Gateway3270::accept_remote(std::uint8_t opt) const {
  return Gateway::accept_remote(opt) || opt == option::kTn3270e;
}

void Gateway3270::on_option_changed(std::uint8_t opt) {
  if (opt == option::kTn3270e && remote_enabled(opt)) {
    send_subnegotiation(opt, Bytes{kSend, kDeviceType});
  }
}

void Gateway3270::on_subnegotiation(std::uint8_t opt, ByteView data) {
  if (opt != option::kTn3270e || data.size() < 2 || data[1] != kRequest) {
    return;
  }
  if (data[0] == kDeviceType) {
    // The type goes back to the session, with the name of the unit. The
    // session can ask for a name, but the address selects the unit.
    const ByteView type = data.subspan(2);
    const auto end = std::ranges::find_if(type, [](std::uint8_t byte) { return byte <= kConnect; });
    const std::string name(type.begin(), end);
    printer_ = name.starts_with("IBM-3287");
    Bytes answer{kDeviceType, kIs};
    answer.insert(answer.end(), name.begin(), name.end());
    answer.push_back(kConnect);
    for (const char c : unit_name()) {
      answer.push_back(static_cast<std::uint8_t>(c));
    }
    send_subnegotiation(opt, answer);
  } else if (data[0] == kFunctions) {
    // A unit can do each function that the session knows.
    Bytes answer{kFunctions, kIs};
    for (const std::uint8_t function : data.subspan(2)) {
      if (function < Tn3270e::FunctionCount) {
        functions_.set(function);
        answer.push_back(function);
      }
    }
    send_subnegotiation(opt, answer);
    connect();
  }
}

// ---------------------------------------------------------------------------
// From the session to the host

void Gateway3270::on_command(std::uint8_t command) {
  HalfSession* const session = unit_.session();
  if (session == nullptr) {
    return;
  }
  if (command == tn::kInterrupt) {
    session->signal();
  } else if (command == tn::kAbortOutput) {
    unit_.hold_application(!unit_.application_held());
  }
}

void Gateway3270::on_record(ByteView record) {
  if (record.size() < kHeaderSize) {
    return;
  }
  const ByteView data = record.subspan(kHeaderSize);
  HalfSession* const session = unit_.session();
  switch (record[0]) {
    case kData3270:
    case kDataScs:
      if (session != nullptr) {
        // The data of a read command is also the answer to the command.
        if (!open_.empty()) {
          session->answer(open_.back());
          open_.clear();
        }
        session->send(data);
        may_send_ = session->may_send();
      }
      break;
    case kResponse: on_response(record); break;
    case kDataSscp: unit_.send_control_text(data); break;
    default: break;
  }
}

/// Use the answer of the session to a chain.
/// @param record  The header and the cause.
void Gateway3270::on_response(ByteView record) {
  const int sequence = read16(record, 3);
  const auto found = std::ranges::find_if(open_, [&](int id) { return (id & 0x7fff) == sequence; });
  if (found == open_.end() || unit_.session() == nullptr) {
    return;
  }
  const int id = *found;
  open_.erase(open_.begin(), found + 1);
  const std::uint8_t cause = record.size() > kHeaderSize ? record[kHeaderSize] : kCommandReject;
  unit_.session()->answer(id, record[2] == kNegative ? sense_of(cause) : kNoSense);
}

// ---------------------------------------------------------------------------
// From the host to the session

/// Send a record with a header to the session.
/// @param type      The type of the data.
/// @param request   The request flag.
/// @param response  The response flag.
/// @param sequence  The number of the record.
/// @param data      The data.
void Gateway3270::send_typed(std::uint8_t type, std::uint8_t request, std::uint8_t response, int sequence, ByteView data) {
  Bytes record{type, request, response};
  append16(record, sequence & 0x7fff);
  append(record, data);
  send_record(record);
}

bool Gateway3270::accepts(LuType type) const { return printer_ ? type != LuType::Display : type == LuType::Display; }

void Gateway3270::on_active(bool active) {
  if (active) {
    offer_control_point();
  }
}

/// Let the user type text for the control point, for example a logon command.
/// Some hosts do not send a message when they activate a unit, and a session
/// can send text only after it gets text. Thus the gateway sends an empty one.
void Gateway3270::offer_control_point() {
  if (!printer_) {
    on_control_text({});
  }
}

void Gateway3270::on_control_text(ByteView text) { send_typed(kDataSscp, 0, 0, 0, text); }

void Gateway3270::on_bind(ByteView request) {
  open_.clear();
  may_send_ = true;
  send_typed(kBindImage, 0, 0, 0, request);
}

void Gateway3270::on_unbind(std::uint8_t type) {
  open_.clear();
  send_typed(kUnbind, 0, 0, 0, Bytes{type});
  // After the type 2, the host starts a different session immediately.
  if (type != code::kBindFollows && unit_.status().active) {
    offer_control_point();
  }
}

void Gateway3270::on_chain(const Chain& chain) {
  const bool text = unit_.session()->parameters().type == LuType::CharacterPrinter;
  // The session always answers, thus the order of the responses is correct.
  // The half-session sends only the ones that the host wants.
  open_.push_back(chain.id);
  may_send_ = chain.may_send;
  send_typed(text ? kDataScs : kData3270, chain.may_send ? kSendData : 0, kAlwaysResponse, chain.id, chain.data);
  if (printer_ && chain.end_bracket) {
    send_typed(kPrintEndOfJob, 0, 0, 0, {});
  }
}

bool Gateway3270::on_bid() {
  may_send_ = false;
  send_typed(kBid, 0, 0, 0, {});
  return true;
}

void Gateway3270::update() {
  const HalfSession* const session = unit_.session();
  if (session != nullptr && !printer_ && functions_[Tn3270e::ContentionResolution] && session->may_send() && !may_send_) {
    may_send_ = true;
    send_typed(kData3270, kSendData, 0, 0, {});
  }
}

// ---------------------------------------------------------------------------
// The link

SnaLink::SnaLink(std::shared_ptr<Node> node, std::uint8_t address)
    : node_(std::move(node)), unit_(node_->unit(address)) {}

SnaLink::~SnaLink() { close(); }

void SnaLink::open() {
  close();
  if (unit_.has_user()) {
    set_state(LinkState::Failed, "A different session uses this logical unit (LU).");
    return;
  }
  node_->open();
  if (node_->type() == NodeType::Type1) {
    gateway_ = std::make_unique<Gateway5250>(unit_);
  } else {
    gateway_ = std::make_unique<Gateway3270>(unit_);
  }
  set_state(LinkState::Connecting);
}

void SnaLink::close() {
  if (gateway_) {
    release();
    set_state(LinkState::Closed);
  }
}

/// Stop the use of the unit. The last session also closes the node.
void SnaLink::release() {
  gateway_.reset();
  // The host learns that the unit is off.
  node_->run();
  if (!node_->in_use() && node_->link().state() != LinkState::Failed) {
    node_->close();
  }
}

Bytes SnaLink::poll() {
  if (!gateway_) {
    return {};
  }
  node_->run();
  const LinkState network = node_->link().state();
  if (network == LinkState::Open) {
    if (state() == LinkState::Connecting) {
      set_state(LinkState::Open);
      gateway_->start();
    }
    gateway_->update();
  } else if (network == LinkState::Failed || state() == LinkState::Open) {
    const std::string error = node_->link().error();
    release();
    set_state(LinkState::Failed, error.empty() ? "The SNA connection ended." : error);
    return {};
  }
  return gateway_->take_output();
}

void SnaLink::send(ByteView data) {
  if (gateway_) {
    gateway_->receive(data);
  }
}

}  // namespace openpcomm::sna
