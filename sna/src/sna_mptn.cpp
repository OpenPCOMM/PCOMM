// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_mptn.h"

#include <algorithm>
#include <utility>

#include "openpcomm/sna_bind.h"

namespace openpcomm::sna::mptn {

namespace {

constexpr std::uint8_t kUnitFamily = 0x0b, kOneNode = 0x01;
constexpr std::size_t kRecordLength = 4, kPrefix = 4;

// The bits of the flags.
constexpr std::uint8_t kResponse = 0x80, kNegative = 0x40, kRejected = 0x20, kGatewayMustKnow = 0x08,
                       kNodeMustKnow = 0x02, kNotKnown = 0x01;

// MPTN_Connect.
constexpr std::uint8_t kTimeToLive = 16, kEndsBothDirections = 0x20;
constexpr std::uint32_t kMaximumExpedited = 95;  // The longest expedited message of SNA.
constexpr std::size_t kRequirements = 15;

/// Return the flags of a command or an optional field: what a node does if
/// it does not know the part.
std::uint8_t flags_of(CommandType type) {
  switch (type) {
    case CommandType::Connect: return kGatewayMustKnow | kNodeMustKnow;
    case CommandType::Expedited: return kNodeMustKnow;
    default: return 0;
  }
}
std::uint8_t flags_of(std::uint8_t field) {
  switch (field) {
    case field::kServiceMode: return kGatewayMustKnow;
    case field::kData: return kNodeMustKnow;
    case field::kCompensations: return kGatewayMustKnow | kNodeMustKnow;
    default: return 0;
  }
}

/// Read a part that starts with its length, which includes that byte.
/// @param rest  The bytes. This function removes the part.
/// @return Nothing if the part is not complete.
std::optional<ByteView> take_part(ByteView& rest) {
  if (rest.empty() || rest[0] == 0 || rest[0] > rest.size()) {
    return std::nullopt;
  }
  const ByteView out = rest.subspan(1, rest[0] - std::size_t{1});
  rest = rest.subspan(rest[0]);
  return out;
}

/// Read an address.
/// @param rest  The bytes. This function removes the address.
std::optional<Bytes> take_address(ByteView& rest) {
  constexpr std::size_t kTypes = 2;
  const ByteView all = rest;
  if (rest.size() < kTypes) {
    return std::nullopt;
  }
  rest = rest.subspan(kTypes);
  if (!take_part(rest) || !take_part(rest)) {
    return std::nullopt;
  }
  return Bytes(all.begin(), rest.begin());
}

/// Write a part with its length, which includes that byte.
void append_part(Bytes& out, ByteView data) {
  out.push_back(static_cast<std::uint8_t>(data.size() + 1));
  append(out, data);
}

}  // namespace

Bytes make_address(std::uint8_t family, ByteView node, ByteView local) {
  Bytes out{family, kOneNode};
  append_part(out, node);
  append_part(out, local);
  return out;
}

Bytes unit_address(const std::string& name) { return make_address(kUnitFamily, to_ebcdic(name)); }

std::string unit_name(ByteView address) {
  constexpr std::size_t kNode = 2;
  if (address.size() < kNode || address[0] != kUnitFamily) {
    return "";
  }
  ByteView rest = address.subspan(kNode);
  return from_ebcdic(take_part(rest).value_or(ByteView{}));
}

Bytes Command::encode() const {
  Bytes out{static_cast<std::uint8_t>(type),
            static_cast<std::uint8_t>(flags_of(type) | (response ? kResponse : 0) | (negative ? kNegative | kRejected : 0)),
            0x00, 0x00};
  switch (type) {
    case CommandType::Connect:
      out.push_back(kTimeToLive);
      append(out, destination);
      append(out, source);
      append_part(out, suffix);
      out.push_back(kRequirements);
      append32(out, maximum_record);
      append32(out, kMaximumExpedited);
      append32(out, kMaximumExpedited);
      out.push_back(kEndsBothDirections);
      out.push_back(0x00);  // The position of the expedited data has no mark.
      for (const auto& [key, value] : fields) {
        out.push_back(key);
        out.push_back(flags_of(key));
        append16(out, static_cast<int>(value.size() + kPrefix));
        append(out, value);
      }
      break;
    case CommandType::Expedited:
      append16(out, number);
      append(out, source);
      append_part(out, suffix);
      break;
    case CommandType::Alive: append(out, nodes); break;
  }
  // This length does not include the data of the user.
  out[2] = static_cast<std::uint8_t>(out.size() >> 8);
  out[3] = static_cast<std::uint8_t>(out.size());
  if (type == CommandType::Expedited && !response) {
    out.push_back(static_cast<std::uint8_t>(header));
    append(out, data);
  }
  Bytes record;
  append32(record, static_cast<std::uint32_t>(out.size() + kRecordLength));
  append(record, out);
  return record;
}

std::optional<Command> Command::decode(ByteView record) {
  constexpr std::size_t kHeaders = kRecordLength + kPrefix;
  if (record.size() < kHeaders || read32(record, 0) != record.size()) {
    return std::nullopt;
  }
  const ByteView all = record.subspan(kRecordLength);
  const auto length = static_cast<std::size_t>(read16(all, 2));
  if (length < kPrefix || length > all.size()) {
    return std::nullopt;
  }
  Command out;
  out.type = static_cast<CommandType>(all[0]);
  out.response = (all[1] & kResponse) != 0;
  out.negative = out.response && (all[1] & kNegative) != 0;
  ByteView rest = all.subspan(kPrefix, length - kPrefix);

  const auto take_connection = [&] {
    const auto source = take_address(rest);
    const auto suffix = source ? take_part(rest) : std::nullopt;
    if (suffix) {
      out.source = *source;
      out.suffix.assign(suffix->begin(), suffix->end());
    }
    return suffix.has_value();
  };
  if (out.type == CommandType::Alive) {
    out.nodes.assign(rest.begin(), rest.end());
    return out;
  }
  if (out.type == CommandType::Expedited) {
    constexpr std::size_t kNumber = 2;
    if (rest.size() < kNumber) {
      return std::nullopt;
    }
    out.number = static_cast<std::uint16_t>(read16(rest, 0));
    rest = rest.subspan(kNumber);
    const ByteView user = all.subspan(length);
    if (!take_connection() || (!out.response && user.empty())) {
      return std::nullopt;
    }
    if (!out.response) {
      out.header = static_cast<Header>(user[0]);
      out.data.assign(user.begin() + 1, user.end());
    }
    return out;
  }
  if (out.type != CommandType::Connect || rest.empty()) {
    return std::nullopt;
  }
  rest = rest.subspan(1);
  const auto destination = take_address(rest);
  if (!destination || !take_connection()) {
    return std::nullopt;
  }
  out.destination = *destination;
  const auto requirements = take_part(rest);
  if (!requirements || requirements->size() + 1 < kRequirements) {
    return std::nullopt;
  }
  out.maximum_record = read32(*requirements, 0);
  while (rest.size() >= kPrefix) {
    const auto size = static_cast<std::size_t>(read16(rest, 2));
    if (size < kPrefix || size > rest.size()) {
      return std::nullopt;
    }
    const ByteView value = rest.subspan(kPrefix, size - kPrefix);
    out.fields.try_emplace(rest[0], value.begin(), value.end());
    rest = rest.subspan(size);
  }
  return out;
}

Bytes make_record(Header header, ByteView data) {
  Bytes out;
  append32(out, static_cast<std::uint32_t>(data.size() + kRecordLength + 1));
  out.push_back(static_cast<std::uint8_t>(header));
  append(out, data);
  return out;
}

bool take_record(Bytes& input, std::optional<Bytes>& record) {
  // No message of SNA is longer than the size of a request unit.
  constexpr std::size_t kLongest = 0x12000;
  record.reset();
  if (input.size() < kRecordLength) {
    return true;
  }
  const std::size_t length = read32(input, 0);
  if (length <= kRecordLength || length > kLongest) {
    return false;
  }
  if (input.size() >= length) {
    const auto end = input.begin() + static_cast<std::ptrdiff_t>(length);
    record.emplace(input.begin(), end);
    input.erase(input.begin(), end);
  }
  return true;
}

}  // namespace openpcomm::sna::mptn
