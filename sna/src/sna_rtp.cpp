// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_rtp.h"

#include <algorithm>
#include <utility>

namespace openpcomm::sna::rtp {

using namespace std::chrono_literals;

namespace {

/// Return true if a number is before a different one. The numbers start
/// again at zero after the largest one.
bool is_before(std::uint32_t left, std::uint32_t right) { return static_cast<std::int32_t>(left - right) < 0; }

// The space for a status with two parts and a question for the speed.
constexpr std::size_t kOptions = 20 + 2 * 8 + 12;
constexpr std::size_t kSpans = 2;
// The largest quantities that one side keeps.
constexpr std::size_t kMaximumBlocks = 256, kMaximumMessage = 1 << 20;

/// Return the limits and the speed that this side tells.
/// @param capacity  The speed of the slowest link in Kbps.
Segment make_rate_setup(std::uint32_t capacity) {
  const auto time = [&](std::uint32_t bits) {
    return static_cast<std::uint32_t>(std::uint64_t{bits} * 1000 / std::max(capacity, 1U));
  };
  // The limits are one and ten packets with 1000 bytes.
  return Rate{Rate::Type::Setup, Rate::Action::Normal, {time(8000), time(80000), capacity, time(1200)}}.encode();
}

}  // namespace

Connection::Connection(Options options, Segment setup, Segment switching)
    : options_(std::move(options)), starts_(true) {
  setup_ = {std::move(setup), std::move(switching), make_rate_setup(options_.capacity)};
  sender_.start(options_.capacity);
}

Connection::Connection(Options options, const Packet& first)
    : options_(std::move(options)),
      confirms_(true),
      partner_(first.connection & ~Packet::kSenderSelected),
      expected_(first.sequence) {
  Bytes body{0x00, 0x00};
  const std::uint64_t id = options_.id | Packet::kSenderSelected;
  append32(body, static_cast<std::uint32_t>(id >> 32));
  append32(body, static_cast<std::uint32_t>(id));
  setup_ = {Segment::make(SegmentType::Identifier, body), make_rate_setup(options_.capacity)};
  sender_.start(options_.capacity);
  owes_status_ = true;
}

// ---------------------------------------------------------------------------
// From the user

void Connection::send(ByteView message) {
  const std::size_t part = options_.maximum - Packet::kHeader - kOptions;
  std::size_t at = 0;
  do {
    const std::size_t size = std::min(part, message.size() - at);
    const ByteView data = message.subspan(at, size);
    Block& block = blocks_.emplace_back();
    block.sequence = next_;
    block.data.assign(data.begin(), data.end());
    block.first = at == 0;
    at += size;
    block.last = at == message.size();
    next_ = block.end();
  } while (at < message.size());
}

void Connection::send(Signal signal, bool ends) {
  Bytes body;
  append16(body, static_cast<int>(signal));
  signals_ = {Segment::make(SegmentType::Signal, body)};
  signals_went_ = false;
  sends_end_ = ends;
}

// ---------------------------------------------------------------------------
// From the other side

std::vector<Bytes> Connection::receive(const Packet& packet, Rate::Action slowdown, Clock::time_point now) {
  std::vector<Bytes> out;
  if (const Segment* identifier = packet.find(SegmentType::Identifier); identifier != nullptr && starts_) {
    constexpr std::size_t kNumber = 2;
    const ByteView body = identifier->body();
    if (body.size() < kNumber + 8) {
      return out;
    }
    partner_ = (std::uint64_t{read32(body, kNumber)} << 32 | read32(body, kNumber + 4)) & ~Packet::kSenderSelected;
    expected_ = packet.sequence;
    starts_ = false;
    setup_.clear();
  }
  if (starts_) {
    return out;
  }
  if ((packet.connection & Packet::kSenderSelected) == 0 && std::exchange(confirms_, false)) {
    setup_.clear();
  }
  receiver_.warn(slowdown);
  for (const Segment& segment : packet.segments) {
    if (segment.type == SegmentType::Status) {
      if (const auto status = Status::decode(segment)) {
        on_status(*status, now);
      }
    } else if (segment.type == SegmentType::Rate) {
      if (const auto rate = Rate::decode(segment)) {
        on_rate(*rate, now);
      }
    } else if (segment.type == SegmentType::Signal && segment.body().size() >= 2) {
      signal_ = static_cast<Signal>(read16(segment.body(), 0));
    } else if (segment.type == SegmentType::Fault) {
      failed_ = true;
    }
  }
  accept(packet, out, now);
  owes_status_ = owes_status_ || packet.asks_status;
  ended_ = ended_ || packet.ends;
  return out;
}

/// Use the data of a packet.
void Connection::accept(const Packet& packet, std::vector<Bytes>& messages, Clock::time_point now) {
  const std::uint32_t size = static_cast<std::uint32_t>(packet.data.size()) + (packet.last ? 1 : 0);
  if (size == 0) {
    // An empty packet tells how many bytes the other side sent.
    if (is_before(expected_, packet.sequence)) {
      empty_gap_ = packet.sequence;
      gap_since_ = gap_since_.value_or(now);
    }
    return;
  }
  if (!is_before(expected_, packet.sequence + size)) {
    owes_status_ = true;  // This side has the data. The status was lost.
    return;
  }
  if (is_before(expected_, packet.sequence)) {
    if (early_.size() < kMaximumBlocks) {
      early_.try_emplace(packet.sequence, Early{packet.data, packet.first, packet.last});
    }
    gap_since_ = gap_since_.value_or(now);
    return;
  }
  // The other side can send a longer part again. Ignore the data before.
  const std::size_t old = std::min<std::size_t>(expected_ - packet.sequence, packet.data.size());
  deliver(ByteView(packet.data).subspan(old), packet.first && old == 0, packet.last, messages);
  expected_ = packet.sequence + size;
  // The parts that arrived earlier can now be complete.
  for (auto found = early_.begin(); found != early_.end();) {
    const std::uint32_t end =
        found->first + static_cast<std::uint32_t>(found->second.data.size()) + (found->second.last ? 1 : 0);
    if (found->first == expected_) {
      deliver(found->second.data, found->second.first, found->second.last, messages);
      expected_ = end;
      early_.erase(found);
      found = early_.begin();
    } else if (!is_before(expected_, end)) {
      found = early_.erase(found);
    } else {
      ++found;
    }
  }
  if (empty_gap_ && !is_before(expected_, *empty_gap_)) {
    empty_gap_.reset();
  }
  if (early_.empty() && !empty_gap_) {
    gap_since_.reset();
  }
}

/// Add a part to the message.
void Connection::deliver(ByteView data, bool first, bool last, std::vector<Bytes>& messages) {
  if (first) {
    message_.clear();
  }
  if (message_.size() + data.size() > kMaximumMessage) {
    failed_ = true;
    return;
  }
  append(message_, data);
  if (last) {
    messages.push_back(std::exchange(message_, {}));
  }
}

/// Use the status of the other side.
void Connection::on_status(const Status& status, Clock::time_point now) {
  if (static_cast<std::int16_t>(status.number - partner_number_) < 0) {
    return;  // It is older than the last one.
  }
  partner_number_ = status.number;
  const bool answers = asked_ && static_cast<std::int16_t>(status.answers - question_) >= 0;
  if (answers) {
    const auto time = std::chrono::duration_cast<Microseconds>(now - *asked_);
    // A question that went again has no clear time.
    if (tries_ == 0) {
      round_trip_ = round_trip_ == 0us ? time : (7 * round_trip_ + time) / 8;
    }
    asked_.reset();
    tries_ = 0;
    // A signal that came after the question did not go yet.
    if (std::exchange(signals_went_, false)) {
      signals_.clear();
      ended_ = ended_ || sends_end_;
    }
  }
  while (!blocks_.empty() && blocks_.front().sent != Clock::time_point{} && !is_before(status.received, blocks_.front().end())) {
    blocks_.pop_front();
  }
  if (!status.gap) {
    return;
  }
  for (Block& block : blocks_) {
    if (block.sent == Clock::time_point{}) {
      break;
    }
    const auto has = [&](const auto& span) { return !is_before(block.sequence, span.first) && !is_before(span.second, block.end()); };
    block.held = block.held || std::ranges::any_of(status.spans, has);
    const bool missing = status.spans.empty() || is_before(block.sequence, status.spans.back().first);
    // The other side can tell the same gap more than one time.
    if (!block.held && missing && now - block.sent >= round_trip_ / 2) {
      block.again = true;
    }
  }
}

/// Use a message of the control of the speed.
void Connection::on_rate(const Rate& rate, Clock::time_point now) {
  if (rate.type == Rate::Type::Setup) {
    receiver_.set_limits(Microseconds(rate.fields[0]), Microseconds(rate.fields[1]));
    if (rate.fields[2] != 0) {
      sender_.start(std::min(rate.fields[2], options_.capacity));
    }
    return;
  }
  if (rate.asks()) {
    if (gap_since_ && now - *gap_since_ >= round_trip_ / 2) {
      receiver_.warn(Rate::Action::Slowdown2);
    }
    owes_rate_ = receiver_.on_request(Microseconds(rate.fields[0]), now);
  }
  if (rate.replies()) {
    sender_.on_reply(rate.action);
  }
}

// ---------------------------------------------------------------------------
// To the other side

/// Return the time to wait for the answer to a question.
Microseconds Connection::timer() const {
  constexpr Microseconds kFirst = 1s, kShortest = 250ms;
  constexpr int kLongestFactor = 4;
  const Microseconds base = round_trip_ == 0us ? kFirst : std::max(2 * round_trip_, kShortest);
  return base * std::min(1 << std::min(tries_, 4), kLongestFactor);
}

/// Return the state of the data from the other side.
Status Connection::status() const {
  Status out;
  out.number = number_;
  out.answers = partner_number_;
  out.received = expected_;
  // Join the parts that follow each other. The keys are not in the order of
  // the numbers after the largest number, but this is not an error: the
  // other side sends more data than necessary one time.
  for (const auto& [sequence, part] : early_) {
    const std::uint32_t end = sequence + static_cast<std::uint32_t>(part.data.size()) + (part.last ? 1 : 0);
    if (!out.spans.empty() && out.spans.back().second == sequence) {
      out.spans.back().second = end;
    } else if (out.spans.size() < kSpans) {
      out.spans.emplace_back(sequence, end);
    } else {
      break;
    }
  }
  if (out.spans.empty() && empty_gap_) {
    out.spans.emplace_back(*empty_gap_, *empty_gap_);
  }
  out.gap = !out.spans.empty();
  return out;
}

/// Return the number of the first byte that did not go.
std::uint32_t Connection::unsent() const {
  const auto found = std::ranges::find(blocks_, Clock::time_point{}, &Block::sent);
  return found == blocks_.end() ? next_ : found->sequence;
}

/// Return the block that must go now, or nullptr.
Connection::Block* Connection::next_block(Clock::time_point now) {
  if (!sender_.may_send(now)) {
    return nullptr;
  }
  std::size_t waiting = 0;
  for (Block& block : blocks_) {
    if (block.again || block.sent == Clock::time_point{}) {
      return waiting < kMaximumBlocks ? &block : nullptr;
    }
    ++waiting;
  }
  return nullptr;
}

/// Make a packet with all information that the other side must get.
/// @param block  The data, or nullptr.
/// @param asks   True to ask for the status.
Connection::Outgoing Connection::make_packet(Block* block, bool asks, Clock::time_point now) {
  Packet packet;
  packet.connection = starts_ ? options_.id | Packet::kSenderSelected : partner_;
  packet.sequence = block != nullptr ? block->sequence : unsent();
  if (starts_) {
    packet.source = options_.source;
  }
  if (!starts_ && (asks || owes_status_)) {
    ++number_;
    packet.segments.push_back(status().encode());
    owes_status_ = false;
  }
  packet.segments.insert(packet.segments.end(), setup_.begin(), setup_.end());
  if (asks) {
    packet.asks_status = true;
    packet.at_once = tries_ > 0 || !signals_.empty();
    question_ = number_;
    asked_ = now;
    packet.segments.insert(packet.segments.end(), signals_.begin(), signals_.end());
    packet.ends = sends_end_ && !signals_.empty();
    signals_went_ = !signals_.empty();
  }
  const bool has_rate = packet.find(SegmentType::Rate) != nullptr;
  const bool measures = !has_rate && block != nullptr && asks && now - measured_ >= std::max(round_trip_, Microseconds(100ms));
  if (!has_rate && (measures || owes_rate_)) {
    Rate rate;
    rate.type = !measures ? Rate::Type::Reply : owes_rate_ ? Rate::Type::RequestAndReply : Rate::Type::Request;
    rate.action = std::exchange(owes_rate_, std::nullopt).value_or(Rate::Action::Normal);
    if (measures) {
      const auto interval = std::chrono::duration_cast<Microseconds>(now - std::exchange(measured_, now));
      rate.fields[0] = static_cast<std::uint32_t>(std::min<Microseconds::rep>(interval.count(), 0xffffffff));
    }
    packet.segments.push_back(rate.encode());
  }
  if (block != nullptr) {
    packet.data = block->data;
    packet.first = block->first;
    packet.last = block->last;
    block->sent = now;
    block->again = false;
  }
  Outgoing out{packet.encode(), packet.find(SegmentType::Status) != nullptr || packet.at_once};
  if (block != nullptr) {
    sender_.on_send(out.data.size(), now);
  }
  return out;
}

std::vector<Connection::Outgoing> Connection::poll(Clock::time_point now) {
  std::vector<Outgoing> out;
  if (failed_ || ended_) {
    // Confirm the last message.
    if (!failed_ && owes_status_) {
      out.push_back(make_packet(nullptr, false, now));
    }
    return out;
  }
  if (asked_ && now - *asked_ >= timer()) {
    if (tries_ >= options_.attempts) {
      failed_ = true;
      return out;
    }
    // Ask again. The answer tells which data is missing.
    ++tries_;
    sender_.on_timeout();
    out.push_back(make_packet(starts_ && !blocks_.empty() ? &blocks_.front() : nullptr, true, now));
    return out;
  }
  if (starts_) {
    // All other data waits until the other side has the connection.
    if (!asked_ && (!blocks_.empty() || must_start_)) {
      out.push_back(make_packet(blocks_.empty() ? nullptr : &blocks_.front(), true, now));
    }
    return out;
  }
  while (Block* block = next_block(now)) {
    out.push_back(make_packet(block, !asked_, now));  // One question for each round trip.
  }
  // Wait for the missing data, because the packets can arrive in a
  // different order.
  if (gap_since_ && now - *gap_since_ >= round_trip_ / 2) {
    owes_status_ = true;
    gap_since_ = now + round_trip_;
  }
  // The end of the data also needs an answer.
  const bool all_sent = !blocks_.empty() && blocks_.back().sent != Clock::time_point{};
  const bool asks = !asked_ && (!signals_.empty() || all_sent);
  if (owes_status_ || owes_rate_ || asks) {
    out.push_back(make_packet(nullptr, asks, now));
  }
  return out;
}

}  // namespace openpcomm::sna::rtp
