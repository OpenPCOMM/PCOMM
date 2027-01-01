// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the headers and the parts of SNA messages. The expected bytes
// come from the public manual GA27-3136, chapters 3 and 4.
#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::words;

namespace {

/// Return the parts of a message in the notation of the scripts.
std::string parts(const Unit& unit, std::size_t maximum) {
  std::string out;
  for (const Bytes& part : PathControl2().split(unit, maximum)) {
    out += (out.empty() ? "" : " | ") + words(part);
  }
  return out;
}

}  // namespace

TEST(sna_header_of_a_request_has_each_indicator) {
  Unit unit;
  unit.address = {2, 1};
  unit.sequence = 0x0102;
  unit.data = bytes("7D 40 40");
  CHECK_EQ(parts(unit, 265), words(bytes("2C 00 01 02 01 02 03 00 00 7D 40 40")));
  unit.formatted = true;
  unit.definite1 = unit.definite2 = unit.exception = unit.pacing = true;
  unit.begin_bracket = unit.end_bracket = unit.change_direction = unit.alternate_code = true;
  unit.larger_window = unit.queued = unit.conditional_end = true;
  CHECK_EQ(words(unit.encode()), words(bytes("0B B7 E9 7D 40 40")));
  unit.category = Category::DataFlow;
  unit.first = false;
  CHECK_EQ(words(unit.encode()), words(bytes("49 B7 E9 7D 40 40")));
}

TEST(sna_header_decode_is_the_inverse_of_encode) {
  for (const char* const text : {"0B B7 E9 7D", "01 00 00 7D", "83 01 00", "87 90 00 08 13 00 01 C8", "6B 80 00 31"}) {
    Unit unit;
    CHECK(unit.decode(bytes(text)));
    CHECK_EQ(words(unit.encode()), words(bytes(text)));
  }
  Unit unit;
  CHECK(!unit.decode(bytes("03 00")));
  CHECK(!unit.decode(bytes("87 90 00 08 13")));
}

TEST(sna_response_has_the_form_of_the_request) {
  Unit data;
  data.address = {2, 1};
  data.definite1 = data.exception = true;
  data.data = bytes("F5 C3");
  // The response to data of a user has no data. The sense data follows the header.
  CHECK_EQ(words(data.make_response(kNotSupported).encode()), words(bytes("87 90 00 10 03 00 00")));
  const Unit bid = make_request({2, 1}, Category::DataFlow, bytes("C8"));
  CHECK_EQ(words(bid.make_response().encode()), words(bytes("CB 80 00 C8")));
  Unit service = make_request({2, 0}, Category::Data, bytes("81 06 20 0C 06"));
  service.formatted = true;
  CHECK_EQ(words(service.make_response().encode()), words(bytes("8B 80 00 81 06 20")));
}

TEST(sna_long_message_goes_in_parts) {
  Unit unit;
  unit.address = {2, 1, true};
  unit.sequence = 5;
  unit.data = Bytes(20, 0xc1);
  // 23 bytes of header and data, in parts of 10 bytes.
  const std::vector<Bytes> list = PathControl2().split(unit, 16);
  CHECK_EQ(list.size(), std::size_t{3});
  CHECK_EQ(words(list[0]), words(bytes("2A 00 01 02 00 05 03 00 00 C1 C1 C1 C1 C1 C1 C1")));
  CHECK_EQ(words(list[1]), words(bytes("22 00 01 02 00 05 C1 C1 C1 C1 C1 C1 C1 C1 C1 C1")));
  CHECK_EQ(words(list[2]), words(bytes("26 00 01 02 00 05 C1 C1 C1")));
}

TEST(sna_parts_join_to_one_message) {
  PathControl2 path;
  CHECK(!path.join(bytes("28 00 02 01 00 05 03 80 00 C1")).unit);
  // An expedited message can arrive between the parts.
  const PathControl::Received signal = path.join(bytes("2D 00 02 01 00 01 4B 80 00 C9 00 01 00 01"));
  CHECK(signal.unit && signal.unit->expedited);
  CHECK(!path.join(bytes("20 00 02 01 00 05 C2 C3")).unit);
  const PathControl::Received done = path.join(bytes("24 00 02 01 00 05 C4"));
  CHECK(done.unit.has_value());
  CHECK_EQ(words(done.unit->data), words(bytes("C1 C2 C3 C4")));
  CHECK_EQ(+done.unit->address.local, 2);
  CHECK_EQ(+done.unit->address.partner, 1);
  CHECK(done.unit->definite1);
}

TEST(sna_parts_with_errors_have_a_cause) {
  PathControl2 path;
  CHECK_EQ(path.join(bytes("2C 00 02")).error, 0x800b0000u);
  CHECK_EQ(path.join(bytes("3C 00 02 01 00 05 03 80 00")).error, +kInvalidFormatId);
  CHECK_EQ(path.join(bytes("24 00 02 01 00 05 C4")).error, +kSegmentError);
  CHECK_EQ(path.join(bytes("2C 00 02 01 00 05 03")).error, 0x40050000u);
  // The number of a part is different from the first one.
  path.join(bytes("28 00 02 01 00 05 03 80 00 C1"));
  CHECK_EQ(path.join(bytes("24 00 02 01 00 06 C4")).error, +kSegmentError);
}

TEST(sna_sizes_in_a_bind_have_a_mantissa_and_an_exponent) {
  // The examples and the table of the manual, figure 5-1.
  CHECK_EQ(BindParameters::decode_size(0xc5), std::size_t{384});
  CHECK_EQ(BindParameters::decode_size(0x85), std::size_t{256});
  CHECK_EQ(BindParameters::decode_size(0xf8), std::size_t{3840});
  CHECK_EQ(BindParameters::decode_size(0x00), std::size_t{0});
}
