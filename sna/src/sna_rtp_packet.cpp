// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_rtp_packet.h"

#include <algorithm>

#include "openpcomm/sna_bind.h"

namespace openpcomm::sna::rtp {

namespace {

constexpr std::size_t kWord = 4;

// The bits of the bytes 8 and 9 of the header.
constexpr std::uint8_t kSetup = 0x40, kFirst = 0x20, kLast = 0x10, kAsksStatus = 0x08, kAtOnce = 0x04;
constexpr std::uint8_t kEnds = 0x80, kHasSource = 0x08, kHasSegments = 0x04;
constexpr std::size_t kFlags1 = 8, kFlags2 = 9, kOffset = 10, kLength = 12, kSequence = 16;

// The vectors in the segments.
constexpr std::uint8_t kNode = 0x00, kNetwork = 0x03, kAddress = 0x05, kLabel = 0x26, kTopic = 0x28, kInstance = 0x39;

/// Return a bit if a condition is true.
constexpr int bit(bool on, int value) { return on ? value : 0; }

/// Add a vector at a multiple of four.
void append_aligned(Bytes& out, std::uint8_t key, ByteView data) {
  align(out);
  append_vector(out, VectorForm::LengthFirst, key, data);
}

/// Add a number with 32 bits as a vector.
void append_instance(Bytes& out, std::uint32_t instance) {
  Bytes data;
  append32(data, instance);
  append_aligned(out, kInstance, data);
}

/// Add the two parts of the name of a node as two vectors.
void append_name(Bytes& out, const std::string& name) {
  const std::size_t dot = name.find('.');
  append_aligned(out, kNetwork, to_ebcdic(name.substr(0, dot)));
  append_aligned(out, kNode, to_ebcdic(dot == std::string::npos ? name : name.substr(dot + 1)));
}

/// Return the vector with the address of the sender, with its first bytes.
Bytes encode_source(const Endpoint& source) {
  Bytes out{0x00, kAddress, 0x00, 0x00};
  append_name(out, source.control_point);
  append_aligned(out, kLabel, source.identifier);
  append_instance(out, source.instance);
  out[0] = static_cast<std::uint8_t>(out.size());
  align(out);
  return out;
}

/// Read the vector with the address of the sender.
/// @param vector  The complete vector.
Endpoint decode_source(ByteView vector) {
  Endpoint out;
  const auto network = find_aligned(vector, kWord, kNetwork), node = find_aligned(vector, kWord, kNode),
             label = find_aligned(vector, kWord, kLabel), instance = find_aligned(vector, kWord, kInstance);
  if (network && node) {
    out.control_point = from_ebcdic(*network) + "." + from_ebcdic(*node);
  }
  if (label) {
    out.identifier.assign(label->begin(), label->end());
  }
  if (instance && instance->size() >= kWord) {
    out.instance = read32(*instance, 0);
  }
  return out;
}

}  // namespace

void align(Bytes& out) { out.resize((out.size() + kWord - 1) / kWord * kWord); }

std::optional<ByteView> find_aligned(ByteView data, std::size_t start, std::uint8_t key) {
  while (start + 2 <= data.size()) {
    const std::size_t length = data[start];
    if (length < 2 || start + length > data.size()) {
      break;
    }
    if (data[start + 1] == key) {
      return data.subspan(start + 2, length - 2);
    }
    start += (length + kWord - 1) / kWord * kWord;
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// The segments

Segment Segment::make(SegmentType type, ByteView body) {
  Segment out{type, {0x00, static_cast<std::uint8_t>(type)}};
  append(out.data, body);
  align(out.data);
  out.data[0] = static_cast<std::uint8_t>(out.data.size() / kWord);
  return out;
}

Segment Status::encode() const {
  Bytes body{static_cast<std::uint8_t>(bit(gap, 0x80)), static_cast<std::uint8_t>(spans.size())};
  append16(body, number);
  append16(body, answers);
  append32(body, received);
  body.resize(body.size() + 2 * kWord);
  for (const auto& [begin, end] : spans) {
    append32(body, begin);
    append32(body, end);
  }
  return Segment::make(SegmentType::Status, body);
}

std::optional<Status> Status::decode(const Segment& segment) {
  constexpr std::size_t kFixed = 18, kSpan = 8;
  const ByteView body = segment.body();
  if (body.size() < kFixed) {
    return std::nullopt;
  }
  Status out;
  out.gap = (body[0] & 0x80) != 0;
  out.number = static_cast<std::uint16_t>(read16(body, 2));
  out.answers = static_cast<std::uint16_t>(read16(body, 4));
  out.received = read32(body, 6);
  for (std::size_t i = 0, at = kFixed; i < body[1] && at + kSpan <= body.size(); ++i, at += kSpan) {
    out.spans.emplace_back(read32(body, at), read32(body, at + kWord));
  }
  return out;
}

Segment Rate::encode() const {
  // The numbers of the requests are only for a mode that this program does
  // not use.
  Bytes body{static_cast<std::uint8_t>(static_cast<int>(type) << 6 | static_cast<int>(action) << 3), 0x00};
  for (std::size_t i = 0; i < (type == Type::Setup ? 4 : 2); ++i) {
    append32(body, fields[i]);
  }
  return Segment::make(SegmentType::Rate, body);
}

std::optional<Rate> Rate::decode(const Segment& segment) {
  const ByteView body = segment.body();
  if (body.size() < 2) {
    return std::nullopt;
  }
  Rate out;
  out.type = static_cast<Type>(body[0] >> 6);
  out.action = static_cast<Action>(std::min(body[0] >> 3 & 7, static_cast<int>(Action::Critical)));
  for (std::size_t i = 0; i < out.fields.size() && 2 + (i + 1) * kWord <= body.size(); ++i) {
    out.fields[i] = read32(body, 2 + i * kWord);
  }
  return out;
}

Segment make_setup(ByteView topic, const Endpoint& target) {
  // Version 1.1. The segment tells the target, and the connection is
  // reliable and has the control of the speed.
  Bytes whole{0x00, 0x00, 0x01, 0x01, 0x98, 0x00, 0x00, 0x00};
  append_aligned(whole, kTopic, topic);
  append_name(whole, target.control_point);
  append_instance(whole, target.instance);
  return Segment::make(SegmentType::Setup, ByteView(whole).subspan(2));
}

Bytes topic_of(const Segment& setup) {
  constexpr std::size_t kVectors = 8;
  const auto found = find_aligned(setup.data, kVectors, kTopic);
  return found ? Bytes(found->begin(), found->end()) : Bytes{};
}

// ---------------------------------------------------------------------------
// The packet

const Segment* Packet::find(SegmentType type) const {
  const auto found = std::ranges::find(segments, type, &Segment::type);
  return found == segments.end() ? nullptr : &*found;
}

Bytes Packet::encode() const {
  Bytes out;
  append32(out, static_cast<std::uint32_t>(connection >> 32));
  append32(out, static_cast<std::uint32_t>(connection));
  out.push_back(static_cast<std::uint8_t>(bit(find(SegmentType::Setup) != nullptr, kSetup) | bit(first, kFirst) |
                                          bit(last, kLast) | bit(asks_status, kAsksStatus) | bit(at_once, kAtOnce)));
  out.push_back(static_cast<std::uint8_t>(bit(ends, kEnds) | bit(source.has_value(), kHasSource) |
                                          bit(!segments.empty(), kHasSegments)));
  append16(out, 0);  // The length of the header comes later.
  append32(out, static_cast<std::uint32_t>(data.size()));
  append32(out, sequence);
  if (source) {
    append(out, encode_source(*source));
  }
  for (const Segment& segment : segments) {
    append(out, segment.data);
  }
  const std::size_t words = out.size() / kWord;
  out[kOffset] = static_cast<std::uint8_t>(words >> 8);
  out[kOffset + 1] = static_cast<std::uint8_t>(words);
  append(out, data);
  return out;
}

std::optional<Packet> Packet::decode(ByteView bytes) {
  if (bytes.size() < kHeader) {
    return std::nullopt;
  }
  const std::size_t header = static_cast<std::size_t>(read16(bytes, kOffset)) * kWord;
  const std::size_t length = read32(bytes, kLength);
  if (header < kHeader || header > bytes.size() || length > bytes.size() - header) {
    return std::nullopt;
  }
  Packet out;
  out.connection = std::uint64_t{read32(bytes, 0)} << 32 | read32(bytes, kWord);
  out.first = (bytes[kFlags1] & kFirst) != 0;
  out.last = (bytes[kFlags1] & kLast) != 0;
  out.asks_status = (bytes[kFlags1] & kAsksStatus) != 0;
  out.at_once = (bytes[kFlags1] & kAtOnce) != 0;
  out.ends = (bytes[kFlags2] & kEnds) != 0;
  out.sequence = read32(bytes, kSequence);
  const ByteView options = bytes.first(header);
  std::size_t at = kHeader;
  if ((bytes[kFlags2] & kHasSource) != 0) {
    if (at >= header || options[at] < kWord || at + options[at] > header) {
      return std::nullopt;
    }
    out.source = decode_source(options.subspan(at, options[at]));
    at += (options[at] + kWord - 1) / kWord * kWord;
  }
  while ((bytes[kFlags2] & kHasSegments) != 0 && at + kWord <= header && options[at] != 0) {
    const std::size_t size = options[at] * kWord;
    if (at + size > header) {
      return std::nullopt;
    }
    const ByteView segment = options.subspan(at, size);
    out.segments.push_back({static_cast<SegmentType>(segment[1]), Bytes(segment.begin(), segment.end())});
    at += size;
  }
  const ByteView data = bytes.subspan(header, length);
  out.data.assign(data.begin(), data.end());
  return out;
}

}  // namespace openpcomm::sna::rtp
