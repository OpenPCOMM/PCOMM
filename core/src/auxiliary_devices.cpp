// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/auxiliary_devices.h"

#include <utility>

#include "ds3270.h"

namespace openpcomm {

using namespace ds3270;

namespace {

constexpr std::uint8_t kQueryReply = 0x81;
constexpr std::uint8_t kDestinationOrigin = 0x02;  // The second byte of a long ID.
constexpr std::size_t kHeader = 4;                 // The length and the type of a query reply.

}  // namespace

std::optional<std::size_t> find_device_id(ByteView reply) {
  constexpr std::uint8_t kDirectAccess = 0x01;
  constexpr std::size_t kIdSize = 4;
  // The parameters are at the end of the reply. Where they start depends on
  // the type. Find a list of parameters that stops at the end and has an ID.
  for (std::size_t start = kHeader; start + kIdSize <= reply.size(); ++start) {
    std::optional<std::size_t> found;
    std::size_t at = start;
    while (at < reply.size() && reply[at] >= 2) {
      if (reply[at] == kIdSize && at + kIdSize <= reply.size() && reply[at + 1] == kDirectAccess) {
        found = at + 2;
      }
      at += reply[at];
    }
    if (at == reply.size() && found) {
      return found;
    }
  }
  return std::nullopt;
}

std::optional<int> AuxiliaryDevices::add(Bytes& reply) {
  if (reply.size() < kHeader || static_cast<std::size_t>(read16(reply, 0)) != reply.size() || reply[2] != kQueryReply) {
    return std::nullopt;
  }
  int id = kNoId;
  if (const auto place = find_device_id(reply)) {
    id = read16(reply, *place);
    if (id == 0) {
      constexpr int kFirst = 1;
      for (id = kFirst; has(id); ++id) {
      }
      reply[*place] = static_cast<std::uint8_t>(id >> 8);
      reply[*place + 1] = static_cast<std::uint8_t>(id);
    }
  }
  if (has(id)) {
    return std::nullopt;
  }
  devices_[id].reply = reply;
  return id;
}

std::vector<ByteView> AuxiliaryDevices::replies() const {
  std::vector<ByteView> out;
  for (const auto& [id, device] : devices_) {
    out.push_back(device.reply);
  }
  return out;
}

std::optional<bool> AuxiliaryDevices::receive(std::uint8_t id, ByteView data) {
  if (id == kLongId && !data.empty() && data[0] == kDestinationOrigin) {
    // The data has the second byte of the type, 2 bytes of flags and the ID.
    constexpr std::size_t kSize = 5, kPlace = 3;
    const int wanted = data.size() < kSize ? kNoId : read16(data, kPlace);
    if (wanted == kNoId || !has(wanted)) {
      return std::nullopt;
    }
    destination_ = wanted;
    return true;
  }
  const int receiver = destination_.value_or(kNoId);
  const auto device = devices_.find(receiver);
  if (device == devices_.end() || (receiver == kNoId && id != kDataTransfer)) {
    return false;
  }
  Bytes& message = device->second.message;
  append16(message, static_cast<int>(data.size()) + 3);
  message.push_back(id);
  append(message, data);
  return true;
}

void AuxiliaryDevices::end_message() {
  destination_.reset();
  for (auto& [id, device] : devices_) {
    if (!device.message.empty()) {
      device.messages.push_back(std::exchange(device.message, {}));
    }
  }
}

std::optional<std::size_t> AuxiliaryDevices::next_size(int id) const {
  const auto device = devices_.find(id);
  return device == devices_.end() || device->second.messages.empty()
             ? std::nullopt
             : std::optional(device->second.messages.front().size());
}

std::optional<Bytes> AuxiliaryDevices::take(int id) {
  if (!next_size(id)) {
    return std::nullopt;
  }
  auto& messages = devices_.at(id).messages;
  Bytes out = std::move(messages.front());
  messages.erase(messages.begin());
  return out;
}

Bytes AuxiliaryDevices::make_record(int id, ByteView fields) {
  Bytes out{kStructuredField};
  if (id != kNoId) {
    constexpr int kSize = 8;
    append16(out, kSize);
    append(out, Bytes{kLongId, kDestinationOrigin, 0, 0});
    append16(out, id);
  }
  append(out, fields);
  return out;
}

}  // namespace openpcomm
