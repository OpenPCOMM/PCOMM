// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_unit.h"

#include <algorithm>

namespace openpcomm::sna {

namespace {

constexpr std::size_t kResponseHeader = 3, kSenseSize = 4;
// A message that is longer than this is an error of the partner.
constexpr std::size_t kMaxUnit = 65536 + 16;
// The bits of byte 0 in the transmission header.
constexpr std::uint8_t kFirstSegment = 0x08, kLastSegment = 0x04, kOtherAssigned = 0x02, kExpedited = 0x01;

/// Return a bit if a condition is true.
constexpr std::uint8_t bit(bool condition, int value) { return condition ? static_cast<std::uint8_t>(value) : 0; }

}  // namespace

Unit make_request(SessionAddress address, Category category, Bytes data) {
  Unit unit;
  unit.address = address;
  unit.category = category;
  unit.data = std::move(data);
  // The control messages always have this form. Only data can be different.
  unit.formatted = category != Category::Data;
  unit.expedited = category == Category::Session;
  unit.definite1 = true;
  return unit;
}

Unit Unit::make_response(std::uint32_t cause) const {
  Unit out;
  out.address = address;
  out.sequence = sequence;
  out.expedited = expedited;
  out.response = true;
  out.category = category;
  out.formatted = formatted;
  out.definite1 = definite1;
  out.definite2 = definite2;
  out.queued = queued;
  if (cause != kNoSense) {
    out.exception = true;
    out.sense = cause;
  }
  // The response has the code of the request: one byte, or the three bytes
  // of a network service header. Data of a user has no code.
  const std::size_t length = category != Category::Data ? 1 : address.partner == 0 && formatted ? 3 : 0;
  out.data.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(std::min(length, data.size())));
  return out;
}

Bytes Unit::encode() const {
  Bytes out;
  out.reserve(kResponseHeader + kSenseSize + data.size());
  out.push_back(static_cast<std::uint8_t>(bit(response, 0x80) | static_cast<int>(category) << 5 | bit(formatted, 0x08) |
                                          bit(sense.has_value(), 0x04) | bit(first, 0x02) | bit(last, 0x01)));
  out.push_back(static_cast<std::uint8_t>(bit(definite1, 0x80) | bit(definite2, 0x20) | bit(exception, 0x10) |
                                          bit(larger_window, 0x04) | bit(queued, 0x02) | bit(pacing, 0x01)));
  out.push_back(static_cast<std::uint8_t>(bit(begin_bracket, 0x80) | bit(end_bracket, 0x40) | bit(change_direction, 0x20) |
                                          bit(alternate_code, 0x08) | bit(conditional_end, 0x01)));
  if (sense) {
    append32(out, *sense);
  }
  append(out, data);
  return out;
}

bool Unit::decode(ByteView bytes) {
  if (bytes.size() < kResponseHeader) {
    return false;
  }
  response = (bytes[0] & 0x80) != 0;
  category = static_cast<Category>(bytes[0] >> 5 & 3);
  formatted = (bytes[0] & 0x08) != 0;
  first = (bytes[0] & 0x02) != 0;
  last = (bytes[0] & 0x01) != 0;
  definite1 = (bytes[1] & 0x80) != 0;
  definite2 = (bytes[1] & 0x20) != 0;
  exception = (bytes[1] & 0x10) != 0;
  larger_window = (bytes[1] & 0x04) != 0;
  queued = (bytes[1] & 0x02) != 0;
  pacing = (bytes[1] & 0x01) != 0;
  begin_bracket = (bytes[2] & 0x80) != 0;
  end_bracket = (bytes[2] & 0x40) != 0;
  change_direction = (bytes[2] & 0x20) != 0;
  alternate_code = (bytes[2] & 0x08) != 0;
  conditional_end = (bytes[2] & 0x01) != 0;
  const bool has_sense = (bytes[0] & 0x04) != 0;
  bytes = bytes.subspan(kResponseHeader);
  sense.reset();
  if (has_sense) {
    if (bytes.size() < kSenseSize) {
      return false;
    }
    sense = read32(bytes, 0);
    bytes = bytes.subspan(kSenseSize);
  }
  data.assign(bytes.begin(), bytes.end());
  return true;
}

std::vector<Bytes> PathControl::split(const Unit& unit, std::size_t maximum) const {
  const Bytes whole = unit.encode();
  // The first part must have the complete header of the message.
  const std::size_t part = std::max(maximum, size_ + kResponseHeader + kSenseSize + 3) - size_;
  std::vector<Bytes> out;
  std::size_t at = 0;
  do {
    const std::size_t count = std::min(part, whole.size() - at);
    Bytes& bytes = out.emplace_back();
    bytes.reserve(size_ + count);
    bytes.push_back(static_cast<std::uint8_t>(format_ | bit(at == 0, kFirstSegment) |
                                              bit(at + count == whole.size(), kLastSegment) |
                                              bit(unit.address.assigned_by_other, kOtherAssigned) |
                                              bit(unit.expedited, kExpedited)));
    write_address(unit, bytes);
    append(bytes, ByteView(whole).subspan(at, count));
    at += count;
  } while (at < whole.size());
  return out;
}

PathControl::Received PathControl::join(ByteView part) {
  Received out;
  if (part.size() < size_) {
    out.error = 0x800b0000;
    return out;
  }
  if ((part[0] & 0xf0) != format_) {
    out.error = kInvalidFormatId;
    return out;
  }
  Unit unit;
  read_address(part.first(size_), unit);
  unit.expedited = (part[0] & kExpedited) != 0;
  const bool first = (part[0] & kFirstSegment) != 0;
  const bool last = (part[0] & kLastSegment) != 0;
  ByteView data = part.subspan(size_);
  const Flow flow{unit.address, unit.expedited};
  const auto waiting = waiting_.find(flow);

  Bytes joined;
  if (first) {
    // A new message removes an incomplete one.
    if (waiting != waiting_.end()) {
      waiting_.erase(waiting);
    }
    if (!last) {
      waiting_[flow] = {unit.sequence, Bytes(data.begin(), data.end())};
      return out;
    }
  } else {
    const bool good = waiting != waiting_.end() && waiting->second.sequence == unit.sequence &&
                      waiting->second.data.size() + data.size() <= kMaxUnit;
    if (!good) {
      if (waiting != waiting_.end()) {
        waiting_.erase(waiting);
      }
      out.error = kSegmentError;
      return out;
    }
    append(waiting->second.data, data);
    if (!last) {
      return out;
    }
    joined = std::move(waiting->second.data);
    waiting_.erase(waiting);
    data = joined;
  }
  if (!unit.decode(data)) {
    out.error = 0x40050000;
    return out;
  }
  out.unit = std::move(unit);
  return out;
}

void PathControl2::write_address(const Unit& unit, Bytes& out) const {
  append(out, Bytes{0, unit.address.partner, unit.address.local});
  append16(out, unit.sequence);
}

void PathControl2::read_address(ByteView header, Unit& unit) const {
  unit.address = {header[2], header[3], (header[0] & kOtherAssigned) != 0};
  unit.sequence = static_cast<std::uint16_t>(read16(header, 4));
}

// The session identifier (LSID) has one bit for the partner: the control
// point or an application. The other bits are the address in this node.
constexpr std::uint8_t kWithApplication = 0x80;

void PathControl3::write_address(const Unit& unit, Bytes& out) const {
  out.push_back(static_cast<std::uint8_t>(bit(unit.address.partner != 0, kWithApplication) | unit.address.local));
}

void PathControl3::read_address(ByteView header, Unit& unit) const {
  unit.address.local = header[1] & 0x7f;
  unit.address.partner = bit((header[1] & kWithApplication) != 0, 1);
}

}  // namespace openpcomm::sna
