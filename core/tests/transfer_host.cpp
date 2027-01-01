// SPDX-License-Identifier: AGPL-3.0-only
#include "transfer_host.h"

#include <algorithm>

#include "test.h"

using namespace openpcomm;

namespace test {

std::optional<Bytes> MemoryFile::read(std::size_t size) {
  if (state_.broken) {
    return std::nullopt;
  }
  const auto from = state_.data.begin() + static_cast<std::ptrdiff_t>(at_);
  size = std::min(size, state_.data.size() - at_);
  at_ += size;
  return Bytes(from, from + static_cast<std::ptrdiff_t>(size));
}

bool MemoryFile::write(ByteView data) {
  append(state_.data, data);
  return !state_.broken;
}

bool MemoryFile::close(bool good) {
  CHECK(!state_.closed);
  state_.closed = true;
  state_.good = good;
  return true;
}

Bytes TransferHost::exchange(const Bytes& record) {
  CHECK(terminal_.receive(record) != CommandResult::BadCommand);
  Bytes reply = terminal_.take_output().value_or(Bytes{});
  CHECK(!terminal_.take_output());
  return reply;
}

// ---------------------------------------------------------------------------
// FieldHost

namespace {

/// Make a record with one or more fields X'D0'.
Bytes fields(std::initializer_list<Bytes> list) {
  Bytes out{0x11};
  for (const Bytes& field : list) {
    append16(out, static_cast<int>(field.size()) + 3);
    out.push_back(0xd0);
    append(out, field);
  }
  return out;
}

const Bytes kCloseRequest{0x41, 0x12};
const Bytes kCloseReply{0x88, 0x00, 0x05, 0xd0, 0x41, 0x09};

/// Make the request Open.
/// @param name  The name of the file, with 7 characters.
Bytes open_request(const std::string& name) {
  Bytes out{0x00, 0x12, 0x01, 0x06, 0x01, 0x01, 0x04, 0x03, 0x0a, 0x0a, 0x00, 0x00, 0x00,
            0x00, 0x11, 0x01, 0x01, 0x00, 0x50, 0x05, 0x52, 0x03, 0xf0, 0x03, 0x09};
  out.insert(out.end(), name.begin(), name.end());
  return out;
}

/// Open a file of the terminal.
void check_open(const Bytes& reply) { CHECK_EQ(reply, Bytes({0x88, 0x00, 0x05, 0xd0, 0x00, 0x09})); }

}  // namespace

Bytes FieldHost::get() {
  check_open(exchange(fields({open_request("FT:DATA")})));
  Bytes out;
  const Bytes cursor{0x45, 0x11, 0x01, 0x05, 0x00, 0x06, 0x00, 0x09, 0x05, 0x01, 0x03, 0x00, 0x00};
  const Bytes request{0x46, 0x11, 0x01, 0x04, 0x00, 0x80};
  for (int number = 1;; ++number) {
    const Bytes reply = exchange(fields({cursor, request}));
    if (reply.size() < 17) {
      CHECK_EQ(reply, Bytes({0x88, 0x00, 0x09, 0xd0, 0x46, 0x08, 0x69, 0x04, 0x22, 0x00}));
      break;
    }
    CHECK_EQ(read16(reply, 1), static_cast<int>(reply.size()) - 1);
    CHECK_EQ(Bytes(reply.begin() + 3, reply.begin() + 8), Bytes({0xd0, 0x46, 0x05, 0x63, 0x06}));
    CHECK_EQ(read16(reply, 10), number);
    CHECK_EQ(Bytes(reply.begin() + 12, reply.begin() + 15), Bytes({0xc0, 0x80, 0x61}));
    CHECK_EQ(read16(reply, 15), static_cast<int>(reply.size()) - 12);
    out.insert(out.end(), reply.begin() + 17, reply.end());
  }
  CHECK_EQ(exchange(fields({kCloseRequest})), kCloseReply);
  return out;
}

/// Send a part of a file or a message.
void FieldHost::insert(ByteView data) {
  constexpr std::size_t kPart = 2000;
  for (int number = 1; !data.empty(); ++number) {
    const ByteView part = data.first(std::min(kPart, data.size()));
    Bytes request{0x47, 0x04, 0xc0, 0x80, 0x61};
    append16(request, static_cast<int>(part.size()) + 5);
    append(request, part);
    const Bytes reply = exchange(fields({{0x47, 0x11, 0x01, 0x05, 0x00, 0x80, 0x00}, request}));
    CHECK_EQ(reply, Bytes({0x88, 0x00, 0x0b, 0xd0, 0x47, 0x05, 0x63, 0x06, 0x00, 0x00,
                           static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number)}));
    data = data.subspan(part.size());
  }
  CHECK_EQ(exchange(fields({kCloseRequest})), kCloseReply);
}

void FieldHost::put(ByteView data) {
  check_open(exchange(fields({open_request("FT:DATA")})));
  insert(data);
}

void FieldHost::finish(const std::string& message) {
  check_open(exchange(fields({open_request("FT:MSG ")})));
  insert(Bytes(message.begin(), message.end()));
}

// ---------------------------------------------------------------------------
// ScreenHost

namespace {

const Bytes kEnterKey{0x7d};
const Bytes kLastData{0x5c, 0xa9};
constexpr std::uint8_t kRequest = 0xc2;

/// Return Set Buffer Address and the address.
Bytes address_order(int position) {
  Bytes out{0x11};
  append(out, Screen3270::encode_address(position, 1920));
  return out;
}

}  // namespace

/// Send a screen of the transfer.
/// @param start    The first characters, and for a request the field.
/// @param content  The data after them.
Bytes ScreenHost::frame(const Bytes& start, const Bytes& content) {
  Bytes record{0xf5, 0xc3};
  append(record, address_order(0));
  append(record, start);
  append(record, content);
  if (start[0] != kRequest) {
    append(record, address_order(1914));
    append(record, Bytes{0x1d, 0xc1});  // An input field for the answer.
  }
  append(record, address_order(1919));
  append(record, Bytes{0x1d, 0xf0});
  return exchange(record);
}

Bytes ScreenHost::control(int status, const std::string& message) {
  Bytes text;
  for (const char c : message) {
    text.push_back(CodePage::find(37)->from_unicode(static_cast<unsigned char>(c)).value_or(0x6f));
  }
  return frame({0xc3, 0x81, static_cast<std::uint8_t>(status >> 8), static_cast<std::uint8_t>(status)}, text);
}

Bytes ScreenHost::get() {
  CHECK_EQ(control(0x8181).at(0), 0x7d);
  Bytes out;
  CutCode code;
  for (int number = 0;; ++number) {
    const Bytes reply = frame({kRequest, 0x1d, 0xc1, 0xc1, CutCode::digit(number)}, {});
    CHECK_EQ(reply.at(0), 0x7d);
    CHECK_EQ(Bytes(reply.begin() + 3, reply.begin() + 6), address_order(2));
    const ByteView field = ByteView(reply).subspan(6);
    CHECK_EQ(field[1], CutCode::digit(number));
    const int length = CutCode::value(field[3]) << 6 | CutCode::value(field[4]);
    const ByteView data = field.subspan(5, static_cast<std::size_t>(length));
    int check = 0;
    for (const std::uint8_t byte : data) {
      check ^= byte;
    }
    CHECK_EQ(field[2], CutCode::digit(check));
    if (std::ranges::equal(data, kLastData)) {
      return out;
    }
    append(out, code.decode(data).value_or(Bytes{}));
  }
}

void ScreenHost::put(ByteView data) {
  constexpr std::size_t kPart = 900;
  CHECK_EQ(control(0x8181).at(0), 0x7d);
  CutCode code;
  int number = 0;
  const auto send = [&](const Bytes& characters) {
    const auto length = static_cast<int>(characters.size());
    const Bytes start{0xc1, CutCode::digit(number++), CutCode::digit(0), CutCode::digit(length >> 6), CutCode::digit(length)};
    CHECK_EQ(frame(start, characters).at(0), 0x7d);
  };
  while (!data.empty()) {
    Bytes characters;
    for (const std::uint8_t byte : data.first(std::min(kPart, data.size()))) {
      code.encode(characters, byte);
    }
    send(characters);
    data = data.subspan(std::min(kPart, data.size()));
  }
  send(kLastData);
}

void ScreenHost::finish(const std::string& message) {
  const bool good = message.starts_with("TRANS03");
  CHECK_EQ(control(good ? 0x8189 : 0x8194, message).at(0), 0x7d);
}

}  // namespace test
