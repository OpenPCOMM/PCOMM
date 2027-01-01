// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_bind.h"

#include <algorithm>
#include <random>

#include "openpcomm/codepage.h"
#include "openpcomm/sna_session.h"
#include "request_codes.h"

namespace openpcomm::sna {

namespace {

constexpr std::size_t kHeader = 2;

// The positions in a BIND.
constexpr std::size_t kType = 1, kFmProfile = 2, kTsProfile = 3, kCommon1 = 6, kCommon2 = 7, kSendWindow = 8, kReceiveWindow = 9,
                      kSendSize = 10, kReceiveSize = 11, kPrimarySend = 12, kPrimaryReceive = 13, kLuTypeAt = 14,
                      kLevel = 15, kSynchronization = 24, kCryptography = 26;
constexpr std::uint8_t kPeerProfile = 19, kPeerTraffic = 7, kLuType6 = 6, kLevel2 = 2, kHasVectors = 0x02,
                       kWholeUnits = 0x80,                       kAdaptive = 0x80, kOneStage = 0x80, kWindow = 0x3f;
// The keys of the structured user data.
constexpr std::uint8_t kModeName = 2, kPrimaryName = 4, kSecondaryName = 5;

/// Reads the fields of a message one after the other.
class Reader {
 public:
  Reader(ByteView data, std::size_t at) : data_(data), at_(at) {}

  /// Return the next field that has its length in the first byte. A message
  /// can omit the empty fields at its end.
  ByteView field() {
    if (at_ >= data_.size()) {
      return {};
    }
    const std::size_t length = std::min<std::size_t>(data_[at_], data_.size() - at_ - 1);
    const ByteView out = data_.subspan(at_ + 1, length);
    at_ += 1 + length;
    return out;
  }
  /// Return the bytes that remain.
  ByteView rest() const { return at_ < data_.size() ? data_.subspan(at_) : ByteView{}; }

 private:
  ByteView data_;
  std::size_t at_;
};

/// Return the position after the options of the cryptography.
std::size_t names_at(ByteView unit) {
  return unit.size() <= kCryptography ? unit.size() : kCryptography + 1 + (unit[kCryptography] & 0x0f);
}

/// Return a reader that is at the name of the secondary unit in a BIND.
Reader after_primary_fields(ByteView unit) {
  Reader out(unit, names_at(unit));
  for (int i = 0; i < 3; ++i) {
    out.field();
  }
  return out;
}

/// Add a field that has its length in the first byte.
void append_field(Bytes& out, ByteView data) {
  out.push_back(static_cast<std::uint8_t>(data.size()));
  append(out, data);
}

}  // namespace

// ---------------------------------------------------------------------------
// Names and control vectors

Bytes to_ebcdic(const std::string& name) {
  Bytes out;
  for (const char c : name) {
    out.push_back(CodePage::find(37)->from_unicode(static_cast<unsigned char>(c)).value_or(0x6f));
  }
  return out;
}

std::string from_ebcdic(ByteView name) {
  std::string out;
  for (const std::uint8_t byte : name) {
    const char32_t character = CodePage::find(37)->to_unicode(byte);
    out.push_back(character >= U' ' && character < 0x7f ? static_cast<char>(character) : '?');
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

bool is_network_name(const std::string& name) {
  const std::size_t dot = name.find('.');
  const auto correct = [](const std::string& part) {
    const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || c == '@' || c == '#' || c == '$'; };
    return !part.empty() && part.size() <= 8 && letter(part[0]) &&
           std::ranges::all_of(part, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
  };
  return dot != std::string::npos && correct(name.substr(0, dot)) && correct(name.substr(dot + 1));
}

void append_vector(Bytes& out, VectorForm form, std::uint8_t key, ByteView data) {
  const bool key_first = form == VectorForm::KeyFirst;
  const auto length = static_cast<std::uint8_t>(data.size() + (key_first ? 0 : kHeader));
  out.push_back(key_first ? key : length);
  out.push_back(key_first ? length : key);
  append(out, data);
}

std::optional<ByteView> find_vector(ByteView vectors, VectorForm form, std::uint8_t key) {
  const bool key_first = form == VectorForm::KeyFirst;
  while (vectors.size() >= kHeader) {
    const std::size_t length = vectors[key_first ? 1 : 0] + (key_first ? kHeader : 0);
    if (length < kHeader || length > vectors.size()) {
      break;
    }
    if (vectors[key_first ? 0 : 1] == key) {
      return vectors.subspan(kHeader, length - kHeader);
    }
    vectors = vectors.subspan(length);
  }
  return std::nullopt;
}

ProcedureId ProcedureId::make(const std::string& control_point) {
  // The number must not occur again after a new start of the program.
  static std::mt19937_64 generator{std::random_device{}()};
  ProcedureId out;
  out.control_point = control_point;
  const std::uint64_t number = generator();
  for (std::size_t i = 0; i < out.number.size(); ++i) {
    out.number[i] = static_cast<std::uint8_t>(number >> (8 * i));
  }
  return out;
}

Bytes ProcedureId::encode() const {
  Bytes out(number.begin(), number.end());
  append_field(out, to_ebcdic(control_point));
  return out;
}

std::optional<ProcedureId> ProcedureId::decode(ByteView data) {
  ProcedureId out;
  if (data.size() <= out.number.size()) {
    return std::nullopt;
  }
  std::copy_n(data.begin(), out.number.size(), out.number.begin());
  out.control_point = from_ebcdic(Reader(data, out.number.size()).field());
  return out;
}

// ---------------------------------------------------------------------------
// BIND

std::uint8_t encode_size(std::size_t size) {
  std::uint8_t exponent = 0;
  while (size >= 16 && exponent < 15) {
    size /= 2;
    ++exponent;
  }
  return static_cast<std::uint8_t>(std::clamp<std::size_t>(size, 8, 15) << 4 | exponent);
}

Bytes PeerBind::encode() const {
  // A negotiable BIND. The two sides can send chains of each length, and
  // the headers of the programs. The sides take turns, and the primary unit
  // starts and also wins if the two sides start at the same time. The
  // messages have no segments, because their size fits in the link.
  Bytes out{code::kBind, 0x00, kPeerProfile, kPeerTraffic, 0xb0, 0xb0, kWholeUnits | 0x50, 0xb3};
  out.push_back(static_cast<std::uint8_t>(secondary_window));
  out.push_back(static_cast<std::uint8_t>((adaptive ? kAdaptive : 0) | primary_window));
  out.push_back(encode_size(send_size));
  out.push_back(encode_size(receive_size));
  out.push_back(static_cast<std::uint8_t>(kOneStage | primary_window));
  out.push_back(static_cast<std::uint8_t>(secondary_window));
  append(out, Bytes{kLuType6, kLevel2, 0, 0, 0, 0, 0, 0, 0, 0});
  // The programs can ask for a confirmation.
  out.push_back(static_cast<std::uint8_t>(0x20 | (parallel ? 0x03 : 0x00)));
  append(out, Bytes{0x00, 0x00});
  append_field(out, to_ebcdic(primary));

  Bytes user{0x00};
  const auto subfield = [&](std::uint8_t key, const std::string& name) {
    user.push_back(static_cast<std::uint8_t>(name.size() + 1));
    user.push_back(key);
    append(user, to_ebcdic(name));
  };
  subfield(kModeName, mode);
  subfield(kPrimaryName, primary);
  append_field(out, user);
  out.push_back(0x00);  // No correlation field.
  append_field(out, to_ebcdic(secondary));

  if (!route.empty()) {
    append_vector(out, VectorForm::KeyFirst, vector::kRoute, route);
  }
  if (!class_of_service.empty()) {
    Bytes data{static_cast<std::uint8_t>(network_priority ? 0x04 : 0x01)};
    append_field(data, to_ebcdic(class_of_service));
    append_vector(out, VectorForm::KeyFirst, vector::kClassOfService, data);
  }
  append_vector(out, VectorForm::KeyFirst, vector::kProcedure, procedure.encode());
  return out;
}

Bytes PeerBind::encode_response(ByteView request) const {
  const std::size_t names = names_at(request);
  Bytes out(request.begin(), request.begin() + static_cast<std::ptrdiff_t>(std::min(names, request.size())));
  const auto window = [&](std::size_t at, int value, int flags) {
    out[at] = static_cast<std::uint8_t>((request[at] & flags) | (adaptive ? 0 : value));
  };
  window(kSendWindow, secondary_window, kOneStage);
  window(kReceiveWindow, primary_window, 0);
  out[kReceiveWindow] |= adaptive ? kAdaptive : 0;
  window(kPrimarySend, primary_window, kOneStage);
  window(kPrimaryReceive, secondary_window, 0);
  out[kCommon1] |= kWholeUnits;
  out[kSendSize] = encode_size(send_size);
  out[kReceiveSize] = encode_size(receive_size);
  // No password functions, and the confirmation is the highest level.
  out[kSynchronization - 2] = out[kSynchronization - 1] = 0;
  out[kSynchronization] = static_cast<std::uint8_t>((out[kSynchronization] & 0x03) | 0x20);
  out[kSynchronization + 1] = 0;  // No compression.

  out.push_back(0x00);  // The response has no name of the primary unit.
  Bytes user{0x00};
  for (const auto& [key, name] : {std::pair{kModeName, mode}, std::pair{kSecondaryName, secondary}}) {
    user.push_back(static_cast<std::uint8_t>(name.size() + 1));
    user.push_back(key);
    append(user, to_ebcdic(name));
  }
  append_field(out, user);
  Reader reader(request, names);
  reader.field();
  reader.field();
  append_field(out, reader.field());
  out.push_back(0x00);
  if ((request[kCommon2] & kHasVectors) != 0) {
    append_vector(out, VectorForm::KeyFirst, vector::kProcedure, procedure.encode());
  }
  return out;
}

std::optional<PeerBind> PeerBind::decode(ByteView unit) {
  if (unit.size() < kCryptography || unit[kType] != 0 || unit[kFmProfile] != kPeerProfile ||
      unit[kTsProfile] != kPeerTraffic || (unit[kLuTypeAt] & 0x7f) != kLuType6 || unit[kLevel] != kLevel2) {
    return std::nullopt;
  }
  PeerBind out;
  out.adaptive = (unit[kReceiveWindow] & kAdaptive) != 0;
  out.secondary_window = unit[kSendWindow] & kWindow;
  out.primary_window = unit[kReceiveWindow] & kWindow;
  out.send_size = BindParameters::decode_size(unit[kSendSize]);
  out.receive_size = BindParameters::decode_size(unit[kReceiveSize]);
  out.parallel = (unit[kSynchronization] & 0x02) != 0;

  Reader reader(unit, names_at(unit));
  out.primary = from_ebcdic(reader.field());
  const ByteView user = reader.field();
  reader.field();
  out.secondary = from_ebcdic(reader.field());
  if (!user.empty() && user[0] == 0) {
    Reader fields(user, 1);
    for (ByteView field = fields.field(); !field.empty(); field = fields.field()) {
      const std::string name = from_ebcdic(field.subspan(1));
      switch (field[0]) {
        case kModeName: out.mode = name; break;
        case kPrimaryName: out.primary = name; break;
        case kSecondaryName: out.secondary = name; break;
        default: break;
      }
    }
  }
  if ((unit[kCommon2] & kHasVectors) != 0) {
    const ByteView vectors = reader.rest();
    if (const auto data = find_vector(vectors, VectorForm::KeyFirst, vector::kProcedure)) {
      out.procedure = ProcedureId::decode(*data).value_or(ProcedureId{});
    }
    if (const auto data = find_vector(vectors, VectorForm::KeyFirst, vector::kClassOfService); data && !data->empty()) {
      out.network_priority = ((*data)[0] & 0x04) != 0;
      out.class_of_service = from_ebcdic(Reader(*data, 1).field());
    }
  }
  return out;
}

std::string PeerBind::secondary_name(ByteView unit) {
  Reader reader = after_primary_fields(unit);
  return from_ebcdic(reader.field());
}

std::optional<ProcedureId> PeerBind::procedure_of(ByteView unit) {
  if (unit.size() <= kCommon2 || (unit[kCommon2] & kHasVectors) == 0) {
    return std::nullopt;
  }
  Reader reader = after_primary_fields(unit);
  reader.field();
  const auto data = find_vector(reader.rest(), VectorForm::KeyFirst, vector::kProcedure);
  return data ? ProcedureId::decode(*data) : std::nullopt;
}

Bytes add_session_address(ByteView request, ByteView response, std::uint64_t address) {
  Bytes out(response.begin(), response.end());
  if (out.size() <= kCryptography && request.size() > kCryptography) {
    // The vector can only follow the complete response. Write the fixed part
    // of the request, and the empty fields.
    const std::size_t names = names_at(request);
    out.assign(request.begin(), request.begin() + static_cast<std::ptrdiff_t>(std::min(names, request.size())));
    Reader reader(request, names);
    reader.field();
    reader.field();
    append(out, Bytes{0x00, 0x00});
    append_field(out, reader.field());
    out.push_back(0x00);
    if (const auto procedure = PeerBind::procedure_of(request)) {
      append_vector(out, VectorForm::KeyFirst, vector::kProcedure, procedure->encode());
    }
  }
  Bytes number;
  append32(number, static_cast<std::uint32_t>(address >> 32));
  append32(number, static_cast<std::uint32_t>(address));
  append_vector(out, VectorForm::KeyFirst, vector::kSessionAddress, number);
  return out;
}

std::optional<std::uint64_t> session_address_of(ByteView response) {
  Reader reader = after_primary_fields(response);
  reader.field();
  const auto data = find_vector(reader.rest(), VectorForm::KeyFirst, vector::kSessionAddress);
  if (!data || data->size() < 8) {
    return std::nullopt;
  }
  return std::uint64_t{read32(*data, 0)} << 32 | read32(*data, 4);
}

Bytes make_unbind(const ProcedureId& procedure, std::uint32_t cause) {
  constexpr std::uint8_t kSessionFailure = 0xfe, kCleanup = 0x0f;
  Bytes out{code::kUnbind, cause == kNoSense ? kCleanup : kSessionFailure};
  append32(out, cause);
  Bytes sense;
  append32(sense, cause);
  append_vector(out, VectorForm::KeyFirst, vector::kSenseData, sense);
  append_vector(out, VectorForm::KeyFirst, vector::kProcedure, procedure.encode());
  return out;
}

Bytes make_route(int group, const std::string& partner) {
  Bytes identifier{static_cast<std::uint8_t>(group)};
  append_field(identifier, to_ebcdic(partner));
  identifier.push_back(0x00);  // Not a shared network.
  Bytes descriptor;
  append_vector(descriptor, VectorForm::LengthFirst, 0x80, identifier);
  // One connection, and this node already used it.
  Bytes out{0x01, 0x01};
  append_vector(out, VectorForm::LengthFirst, vector::kGroupDescriptor, descriptor);
  return out;
}

}  // namespace openpcomm::sna
