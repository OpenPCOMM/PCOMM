// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_anynet.h"

#include <algorithm>
#include <utility>

#include "openpcomm/random.h"
#include "openpcomm/sna_bind.h"
#include "request_codes.h"

namespace openpcomm::sna {

using mptn::Command;
using mptn::CommandType;
using mptn::Header;
namespace field = mptn::field;

namespace {

// A message has its number and its header before the data.
constexpr std::size_t kNumberSize = 2, kHeaders = 5;
constexpr int kDatagrams = 5;       // The tries for a message and for a test.
constexpr std::uint8_t kOutageNews = 0x01;  // The user wants to know about the loss of the partner.

/// Return the code of a session control request or response, or zero.
int request_of(const Unit& unit) { return unit.category == Category::Session && !unit.data.empty() ? unit.data[0] : 0; }

/// Write the part of a message that goes on TCP/IP.
Bytes encode_message(Unit unit) {
  unit.pacing = false;  // TCP does the pacing.
  Bytes out;
  append16(out, unit.sequence);
  append(out, unit.encode());
  return out;
}

/// Return the field for the class of service, which has a name and a number.
Bytes service_mode(const std::string& name) {
  const std::string type = name.starts_with("#") ? name.substr(1) : name;
  const std::uint8_t number = type == "BATCH" ? 2 : type == "INTER" ? 3 : type == "BATCHSC" ? 4 : type == "INTERSC" ? 5 : 1;
  Bytes out{number, static_cast<std::uint8_t>(name.size() + 1)};
  out.insert(out.end(), name.begin(), name.end());
  return out;
}

/// Return the sense data in an UNBIND.
std::uint32_t unbind_cause(ByteView unit) {
  constexpr std::size_t kSenseAt = 2, kSize = 6;
  constexpr std::uint8_t kHasSense = 0xfe;
  return unit.size() >= kSize && unit[1] == kHasSense ? read32(unit, kSenseAt) : std::uint32_t{kUnavailableResource};
}

/// Return the sense data for the cause in a negative response.
std::uint32_t sense_of(const Command& response) {
  constexpr std::size_t kCodeAt = 2, kSize = 4;
  const auto found = response.fields.find(field::kDiagnostics);
  const int code = found != response.fields.end() && found->second.size() >= kSize ? read16(found->second, kCodeAt) : 0;
  switch (code) {
    case 0x01: return kSessionLimit;
    case 0x02: return kUnknownLu;
    default: return kUnavailableResource;
  }
}

}  // namespace

AnyNetCarrier::AnyNetCarrier(std::unique_ptr<StreamPort> streams, std::unique_ptr<DatagramPort> datagrams,
                             Options options)
    : streams_(std::move(streams)), datagrams_(std::move(datagrams)), options_(std::move(options)) {
  if (options_.instance == 0) {
    options_.instance = random_number();
  }
}

void AnyNetCarrier::set_window(void* window, unsigned message) {
  streams_->set_window(window, message);
  datagrams_->set_window(window, message);
}

void AnyNetCarrier::open() {
  reset();
  streams_->open();
  datagrams_->open();
  set_state(LinkState::Connecting);
}

void AnyNetCarrier::close() {
  streams_->close();
  datagrams_->close();
  reset();
  set_state(LinkState::Closed);
}

/// Forget all sessions.
void AnyNetCarrier::reset() {
  sessions_.clear();
  accepted_.clear();
  worked_ = false;
  tests_ = 0;
  last_news_ = options_.now();
}

std::vector<Unit> AnyNetCarrier::poll() {
  Units out;
  for (auto& link : streams_->poll()) {
    accepted_.push_back(std::make_unique<Session>());
    accepted_.back()->link = std::move(link);
  }
  const auto datagrams = datagrams_->poll();
  for (const LinkStatus* port : {static_cast<LinkStatus*>(streams_.get()), static_cast<LinkStatus*>(datagrams_.get())}) {
    if (port->state() == LinkState::Failed) {
      const std::string error = port->error();
      close();
      set_state(LinkState::Failed, error);
      return out;
    }
  }
  if (streams_->state() == LinkState::Open && datagrams_->state() == LinkState::Open) {
    set_state(LinkState::Open);
  }

  for (auto& session : accepted_) {
    use_session(*session, out);
    if (!session->connect.source.empty() && !session->over) {
      const SessionAddress address = session->address;
      sessions_.insert_or_assign(address, std::move(*session));
      session->over = true;
    }
  }
  std::erase_if(accepted_, [](const auto& session) { return session->over; });
  for (auto& [address, session] : sessions_) {
    use_session(session, out);
    do_timers(session, out);
    if (state() != LinkState::Open) {
      return out;
    }
  }
  for (const auto& datagram : datagrams) {
    on_datagram(datagram.data, out);
  }
  std::erase_if(sessions_, [](const auto& item) { return item.second.over; });
  test_host();
  return out;
}

// ---------------------------------------------------------------------------
// From the other node

/// Read the data of a connection.
void AnyNetCarrier::use_session(Session& session, Units& units) {
  if (session.over) {
    return;
  }
  const Bytes data = session.link->poll();
  if (!data.empty()) {
    last_news_ = options_.now();
    tests_ = 0;
    append(session.input, data);
  }
  std::optional<Bytes> record;
  while (!session.over) {
    if (!mptn::take_record(session.input, record)) {
      end_session(session, units);
      return;
    }
    if (!record) {
      break;
    }
    const bool connects = session.phase == Phase::Asks || session.connect.source.empty();
    connects ? on_connect(session, *record, units) : on_record(session, *record, units);
  }
  if (!session.over && session.link->state() == LinkState::Failed) {
    on_link_end(session, units);
  }
}

/// Use the end of a TCP connection.
void AnyNetCarrier::on_link_end(Session& session, Units& units) {
  if (session.phase == Phase::Asks) {
    if (!worked_) {
      // The user must see why the first connection did not start.
      const std::string error = session.link->error();
      streams_->close();
      datagrams_->close();
      set_state(LinkState::Failed, error);
    }
    units.push_back(session.bind.make_response(kPathFailure));
    session.over = true;
    return;
  }
  end_session(session, units);
}

/// Tell the user that a session ended without a message for it.
void AnyNetCarrier::end_session(Session& session, Units& units) {
  if (session.connect.source.empty()) {
    // It has no BIND. Nobody knows about it.
  } else if (session.phase == Phase::Ends) {
    units.push_back(make_request(session.address, Category::Session, {code::kUnbind}).make_response());
  } else if (session.phase != Phase::Answers) {
    units.push_back(make_request(session.address, Category::Session, make_unbind({}, kPathFailure)));
  }
  session.link->close();
  session.over = true;
}

/// Use the first message of a connection.
void AnyNetCarrier::on_connect(Session& session, ByteView record, Units& units) {
  const auto command = Command::decode(record);
  const bool asks = session.phase == Phase::Asks;
  if (!command || command->type != CommandType::Connect || command->response != asks) {
    asks ? on_link_end(session, units) : end_session(session, units);
    return;
  }
  const auto found = command->fields.find(field::kData);
  const Bytes data = found != command->fields.end() ? found->second : Bytes{};
  Unit unit;
  const bool complete = data.size() >= kHeaders && unit.decode(ByteView(data).subspan(kNumberSize));
  if (!asks) {
    if (!complete || request_of(unit) != code::kBind || unit.response) {
      end_session(session, units);
      return;
    }
    session.connect = *command;
    session.address = other_addresses_.next();
    unit.address = session.address;
    unit.expedited = true;
    unit.sequence = static_cast<std::uint16_t>(read16(data, 0));
    session.bind = unit;
    units.push_back(std::move(unit));
    return;
  }
  worked_ = true;
  if (!command->negative && complete && unit.response && !unit.exception) {
    session.phase = Phase::Active;
    const auto tests = command->fields.find(field::kOptionalCompensations);
    session.tests = tests != command->fields.end() &&
                    std::ranges::find(tests->second, static_cast<std::uint8_t>(CommandType::Alive)) != tests->second.end();
    const auto bind = PeerBind::decode(unit.data);
    session.pacer.start(bind && bind->adaptive, 0, 0);
    deliver(session, data, true, units);
    return;
  }
  // The data is the response of the unit, or the BIND again.
  if (complete && unit.response && unit.exception) {
    deliver(session, data, true, units);
  } else {
    units.push_back(session.bind.make_response(sense_of(*command)));
  }
  session.link->close();
  session.over = true;
}

/// Use a message of a connection.
void AnyNetCarrier::on_record(Session& session, ByteView record, Units& units) {
  constexpr std::size_t kHeaderAt = 4;
  const ByteView data = record.subspan(kHeaderAt + 1);
  switch (static_cast<Header>(record[kHeaderAt])) {
    case Header::Segment: append(session.segments, data); break;
    case Header::Record: {
      Bytes all = std::exchange(session.segments, {});
      append(all, data);
      deliver(session, all, false, units);
      break;
    }
    case Header::Expedited:
      session.link->send(mptn::make_record(Header::ExpeditedAnswer, {}));
      // A datagram can be faster.
      if (session.early.erase(session.received++) == 0) {
        deliver(session, data, true, units);
      }
      break;
    case Header::ExpeditedAnswer: {
      const std::uint16_t number = session.answered++;
      std::erase_if(session.waiting,
                    [&](const Waiting& item) { return item.number == number && item.header == Header::Expedited; });
      break;
    }
    case Header::End: deliver(session, data, true, units); break;
    default: break;
  }
}

/// Use a datagram.
void AnyNetCarrier::on_datagram(ByteView data, Units& units) {
  auto command = Command::decode(data);
  if (!command) {
    return;
  }
  last_news_ = options_.now();
  tests_ = 0;
  if (command->type == CommandType::Alive) {
    if (!command->response) {
      command->response = true;
      datagrams_->send(mptn::kPort, command->encode());
    }
    return;
  }
  if (command->type != CommandType::Expedited) {
    return;
  }
  const auto found = std::ranges::find_if(sessions_, [&](const auto& item) {
    return !item.second.over && item.second.connect.source == command->source && item.second.connect.suffix == command->suffix;
  });
  if (found == sessions_.end()) {
    // The session ended, and its answer was lost.
    if (!command->response && command->header == Header::End) {
      answer_datagram(*command);
    }
    return;
  }
  Session& session = found->second;
  if (command->response) {
    const auto answers = [&](const Waiting& item) { return item.number == command->number; };
    const bool ends = session.phase == Phase::Ends && std::ranges::any_of(session.waiting, [&](const Waiting& item) {
                        return answers(item) && item.header == Header::End;
                      });
    std::erase_if(session.waiting, answers);
    if (ends) {
      end_session(session, units);
    }
  } else if (command->header == Header::End) {
    if (session.phase != Phase::Answers) {
      session.phase = Phase::Answers;
      session.end_number = command->number;
      deliver(session, command->data, true, units);
    }
  } else {
    const bool is_new = static_cast<std::int16_t>(command->number - session.received) >= 0;
    if (is_new && session.early.insert(command->number).second) {
      deliver(session, command->data, true, units);
    }
    answer_datagram(*command);
  }
}

/// Give a message to the owner of the session.
/// @param data  The message from its number on.
void AnyNetCarrier::deliver(Session& session, ByteView data, bool expedited, Units& units) {
  Unit unit;
  if (data.size() < kHeaders || !unit.decode(data.subspan(kNumberSize))) {
    return;
  }
  unit.address = session.address;
  unit.sequence = static_cast<std::uint16_t>(read16(data, 0));
  unit.expedited = expedited;
  unit.pacing = false;
  units.push_back(std::move(unit));
}

// ---------------------------------------------------------------------------
// To the other node

void AnyNetCarrier::send(const Unit& unit) {
  const int request = request_of(unit);
  if (request == code::kBind && !unit.response) {
    start_session(unit);
    return;
  }
  const auto found = sessions_.find(unit.address);
  if (found == sessions_.end() || found->second.over) {
    return;
  }
  Session& session = found->second;
  if (request == code::kBind) {
    answer_bind(session, unit);
  } else if (request == code::kUnbind && unit.response) {
    Command answer = session.connect;
    answer.type = CommandType::Expedited;
    answer.number = session.end_number;
    answer_datagram(answer);
    session.link->close();
    session.over = true;
  } else if (request == code::kUnbind && session.phase == Phase::Accepts) {
    // This is the negative answer to a BIND with an identifier.
    answer_bind(session, session.bind.make_response(unbind_cause(unit.data)));
  } else if (request == code::kUnbind) {
    session.phase = Phase::Ends;
    session.waiting.clear();
    send_expedited(session, Header::End, encode_message(unit));
  } else {
    transmit(session, unit);
  }
}

/// Start a connection with a BIND.
void AnyNetCarrier::start_session(const Unit& bind) {
  const auto values = PeerBind::decode(bind.data);
  if (!values || state() != LinkState::Open) {
    return;
  }
  Session& session = sessions_[bind.address] = {};
  session.phase = Phase::Asks;
  session.address = bind.address;
  session.bind = bind;
  Command& command = session.connect;
  command.destination = mptn::unit_address(values->secondary);
  command.source = mptn::unit_address(values->primary);
  append32(command.suffix, options_.instance);
  append32(command.suffix, ++last_suffix_);
  command.maximum_record = static_cast<std::uint32_t>(maximum() + kHeaders);
  Bytes instance;
  append32(instance, options_.instance);
  command.fields = {
      {field::kServiceMode, service_mode(values->class_of_service)},
      {field::kData, encode_message(bind)},
      {field::kCharacteristics, {kOutageNews}},
      {field::kCompensations,
       {static_cast<std::uint8_t>(Header::Record), static_cast<std::uint8_t>(Header::Expedited),
        static_cast<std::uint8_t>(Header::ExpeditedAnswer), static_cast<std::uint8_t>(Header::End),
        static_cast<std::uint8_t>(Header::Segment), static_cast<std::uint8_t>(CommandType::Expedited)}},
      {field::kOptionalCompensations, {static_cast<std::uint8_t>(CommandType::Alive)}},
      {field::kNodeStart, std::move(instance)},
  };
  session.link = streams_->connect();
  session.link->send(command.encode());
}

/// Accept or refuse the connection of the other node.
void AnyNetCarrier::answer_bind(Session& session, const Unit& response) {
  Command command = session.connect;
  command.response = true;
  command.negative = response.exception;
  command.fields[field::kData] = encode_message(response);
  // Send back only the fields that this node knows.
  std::erase_if(command.fields, [](const auto& item) {
    return item.first != field::kServiceMode && item.first != field::kData && item.first != field::kCharacteristics &&
           item.first != field::kCompensations && item.first != field::kOptionalCompensations;
  });
  if (command.negative) {
    // The user (X'0007') of this address refused the connection.
    Bytes cause{0x00, static_cast<std::uint8_t>(CommandType::Connect), 0x00, 0x07, 0x00, 0x00, 0x00, 0x00};
    append(cause, command.destination);
    cause.push_back(0x01);
    command.fields[field::kDiagnostics] = std::move(cause);
  }
  session.link->send(command.encode());
  if (command.negative) {
    session.link->finish();
    session.over = true;
    return;
  }
  const auto bind = PeerBind::decode(response.data.size() > 1 ? response.data : session.bind.data);
  session.pacer.start(bind && bind->adaptive, 0, 0);
  session.phase = Phase::Active;
  session.tests = command.fields.contains(field::kOptionalCompensations);
  worked_ = true;
}

/// Send a message of an active session.
void AnyNetCarrier::transmit(Session& session, const Unit& unit) {
  if (session.phase != Phase::Active) {
    return;
  }
  if (unit.response && unit.pacing && !unit.permits_response()) {
    return;  // A permission for the other side, which TCP replaces.
  }
  if (unit.expedited) {
    send_expedited(session, Header::Expedited, encode_message(unit));
  } else {
    session.link->send(mptn::make_record(Header::Record, encode_message(unit)));
  }
  if (!unit.response && unit.pacing) {
    Unit permission = session.pacer.permit(unit);
    permission.address = unit.address;
    session.permissions.push_back(std::move(permission));
  }
}

/// Send an expedited message, and wait for its answer.
void AnyNetCarrier::send_expedited(Session& session, Header header, Bytes data) {
  Waiting& message =
      session.waiting.emplace_back(Waiting{session.sent++, header, std::move(data), options_.now(), 0});
  if (header == Header::End) {
    send_datagram(session, message);  // The end goes only in a datagram.
  } else {
    session.link->send(mptn::make_record(header, message.data));
  }
}

/// Send an expedited message in a datagram.
void AnyNetCarrier::send_datagram(const Session& session, Waiting& message) {
  Command command;
  command.type = CommandType::Expedited;
  command.number = message.number;
  command.source = session.connect.source;
  command.suffix = session.connect.suffix;
  command.header = message.header;
  command.data = message.data;
  datagrams_->send(mptn::kPort, command.encode());
  message.time = options_.now();
  ++message.datagrams;
}

/// Tell that a datagram arrived.
void AnyNetCarrier::answer_datagram(const Command& command) {
  Command answer;
  answer.type = CommandType::Expedited;
  answer.response = true;
  answer.number = command.number;
  answer.source = command.source;
  answer.suffix = command.suffix;
  datagrams_->send(mptn::kPort, answer.encode());
}

/// Do the work of a session that depends on the time.
void AnyNetCarrier::do_timers(Session& session, Units& units) {
  if (session.over) {
    return;
  }
  if (!session.permissions.empty() && session.link->unsent() == 0) {
    std::ranges::move(session.permissions, std::back_inserter(units));
    session.permissions.clear();
  }
  for (Waiting& message : session.waiting) {
    const auto time = message.datagrams == 0 ? options_.answer_time : options_.again_time;
    if (options_.now() - message.time < time) {
      continue;
    }
    if (message.datagrams > kDatagrams) {
      end_session(session, units);
      return;
    }
    send_datagram(session, message);
  }
}

/// Ask if the other node operates, after a time without news.
void AnyNetCarrier::test_host() {
  const auto now = options_.now();
  const bool used = std::ranges::any_of(sessions_, [](const auto& item) { return item.second.tests; });
  if (!used || now - last_news_ < options_.quiet_time || (tests_ > 0 && now - last_test_ < options_.again_time)) {
    return;
  }
  if (tests_ == kDatagrams) {
    close();
    set_state(LinkState::Failed, "The host does not answer.");
    return;
  }
  constexpr std::uint8_t kIpFamily = 0x02;
  const StreamPort::Route route = streams_->route();
  Bytes port;
  append16(port, mptn::kPort);
  Command command;
  command.type = CommandType::Alive;
  command.nodes = mptn::make_address(kIpFamily, route.own, port);
  append(command.nodes, mptn::make_address(kIpFamily, route.other, port));
  datagrams_->send(mptn::kPort, command.encode());
  last_test_ = now;
  ++tests_;
}

}  // namespace openpcomm::sna
