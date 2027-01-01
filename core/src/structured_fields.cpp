// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/structured_fields.h"

#include <algorithm>

#include "ds3270.h"
#include "openpcomm/codepage.h"

namespace openpcomm {

using namespace ds3270;

CommandResult StructuredFields::structured_fields(ByteView data) {
  CommandResult result = CommandResult::Done;
  while (!data.empty()) {
    if (data.size() < 3) {
      return CommandResult::BadCommand;
    }
    // The length 0 is for a last field that has all of the remaining data.
    const std::size_t length = read16(data, 0) == 0 ? data.size() : read16(data, 0);
    if (length < 3 || length > data.size()) {
      return CommandResult::BadCommand;
    }
    const CommandResult one = structured_field(data[2], data.subspan(3, length - 3));
    if (one == CommandResult::BadCommand || one == CommandResult::BadAddress) {
      return one;
    }
    if (one == CommandResult::Replied) {
      result = one;
    }
    data = data.subspan(length);
  }
  return result;
}

std::optional<CommandResult> StructuredFields::answer_query(ByteView data) {
  constexpr std::uint8_t kQuery = 0x02, kQueryList = 0x03, kList = 0x00, kEquivalent = 0x40, kAll = 0x80;
  constexpr std::uint8_t kAllPartitions = 0xff, kQueryReply = 0x81;
  if (data.size() < 2 || (data[1] != kQuery && data[1] != kQueryList)) {
    return std::nullopt;
  }
  if (data[0] != kAllPartitions || (data[1] == kQueryList && data.size() < 3)) {
    return CommandResult::BadCommand;
  }
  const std::uint8_t request = data[1] == kQuery ? kAll : data[2];
  if (request != kList && request != kEquivalent && request != kAll) {
    return CommandResult::BadCommand;
  }
  const ByteView wanted = request == kList ? data.subspan(3) : ByteView();
  Bytes supported = query_codes();
  const std::size_t own = supported.size();
  const std::vector<ByteView> others = other_replies();
  for (const ByteView other : others) {
    const std::uint8_t code = other[3];
    if (std::ranges::count(supported, code) == 0) {
      supported.push_back(code);  // The summary has each type one time.
    }
  }
  const auto is_wanted = [&](std::uint8_t code) { return wanted.empty() || std::ranges::count(wanted, code) > 0; };
  Bytes fields;
  const auto add = [&](std::uint8_t code) {
    Bytes reply{kQueryReply, code};
    if (code == kSummary) {
      append(reply, supported);
    } else if (code != kNullReply) {
      append_query_reply(reply, code);
    }
    append16(fields, static_cast<int>(reply.size()) + 2);
    append(fields, reply);
  };
  for (const std::uint8_t code : ByteView(supported).first(own)) {
    if (is_wanted(code)) {
      add(code);
    }
  }
  for (const ByteView other : others) {
    if (is_wanted(other[3])) {
      append(fields, other);
    }
  }
  if (fields.empty()) {
    add(kNullReply);
  }
  send_query_reply(std::move(fields));
  return CommandResult::Replied;
}

void StructuredFields::append_character_sets(Bytes& out, const CodePage& codepage, const CharacterSets& sets) {
  // The sizes are then different for each set, and a set can have two bytes.
  constexpr std::uint8_t kDoubleByteFlags = 0x0c, kIsDouble = 0x20, kDoubleByteNumber = 0x80;
  const DoubleBytePage* const double_byte = codepage.double_byte();
  append(out, Bytes{static_cast<std::uint8_t>(sets.flags | (double_byte != nullptr ? kDoubleByteFlags : 0)),
                    sets.symbols, sets.width, sets.height});
  append16(out, static_cast<int>(sets.formats >> 16));
  append16(out, static_cast<int>(sets.formats & 0xffff));
  out.push_back(double_byte != nullptr ? 11 : 7);
  const auto add = [&](const CharacterSet& set) {
    append(out, Bytes{set.number, set.flags, set.id});
    if (double_byte != nullptr) {
      const bool is_double = (set.flags & kIsDouble) != 0;
      append(out, Bytes{static_cast<std::uint8_t>(sets.width * (is_double ? 2 : 1)), sets.height});
      append(out, is_double ? Bytes{0x41, 0x7f} : Bytes{0, 0});
    }
    append16(out, static_cast<int>(set.charset >> 16));
    append16(out, static_cast<int>(set.charset & 0xffff));
  };
  add({0x00, 0x10, 0x00, codepage.charset_id()});
  add({0x01, 0x00, kAplSet, 0x03c30136});  // Character set 963, code page 310.
  if (double_byte != nullptr) {
    add({kDoubleByteNumber, kIsDouble, kDoubleByteSet, double_byte->charset_id()});
  }
  std::ranges::for_each(sets.more, add);
}

}  // namespace openpcomm
