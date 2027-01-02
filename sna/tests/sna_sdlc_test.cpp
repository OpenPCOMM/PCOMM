// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the SDLC station. The control fields come from the public manual
// GA27-3136, figure 1-5.
#include "openpcomm/sna_sdlc.h"

#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::words;

namespace {

/// A line without a network. The tests give and read its bytes.
class MemoryLine : public Link {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  Bytes poll() override { return std::exchange(input, {}); }
  void send(ByteView data) override { append(output, data); }
  void fail() { set_state(LinkState::Failed, "The line has an error."); }

  Bytes input;
  Bytes output;
};

/// Return the settings of the tests.
SdlcLink::Options station_options() {
  SdlcLink::Options options;
  options.identity.number = 0x12345;
  return options;
}

/// A station and the host side of its line.
struct StationTest {
  explicit StationTest(SdlcLink::Options options = station_options()) {
    auto memory = std::make_unique<MemoryLine>();
    line = memory.get();
    station = std::make_unique<SdlcLink>(std::move(memory), std::make_unique<StartStopCode>(), options);
    station->open();
  }
  /// Send a frame of the host.
  /// @return The frames of the answer in the notation of the scripts.
  std::string command(const std::string& text) {
    append(line->input, code.encode(bytes(text)));
    for (Bytes& part : station->poll()) {
      parts.push_back(std::move(part));
    }
    std::string out;
    for (const Bytes& frame : code.decode(std::exchange(line->output, {}))) {
      out += (out.empty() ? "" : " | ") + words(frame);
    }
    return out;
  }
  /// Check the answer to a frame.
  void expect(const std::string& text, const std::string& answer) { CHECK_EQ(command(text), words(bytes(answer))); }

  MemoryLine* line;
  StartStopCode code;
  std::unique_ptr<SdlcLink> station;
  std::vector<Bytes> parts;
};

}  // namespace

TEST(sdlc_check_sequence_is_correct) {
  // The usual test value of this check sequence for the text 123456789.
  CHECK_EQ(StartStopCode::check_sequence(bytes("'123456789'")), 0x906e);
}

TEST(sdlc_frames_have_flags_and_escape_bytes) {
  StartStopCode code;
  const Bytes frame = bytes("C1 7E 7D 01");
  const Bytes line = code.encode(frame);
  CHECK_EQ(words(ByteView(line).first(7)), words(bytes("7E C1 7D 5E 7D 5D 01")));
  CHECK_EQ(+line.back(), 0x7e);
  // The bytes arrive in parts, and a frame with an error is between two good ones.
  Bytes bad = line;
  bad[1] ^= 1;
  Bytes all = line;
  append(all, bad);
  append(all, line);
  std::size_t count = 0;
  for (const std::uint8_t byte : all) {
    for (const Bytes& found : code.decode(ByteView(&byte, 1))) {
      ++count;
      CHECK_EQ(words(found), words(frame));
    }
  }
  CHECK_EQ(count, std::size_t{2});
}

TEST(sdlc_emulated_line_has_a_fixed_check_sequence) {
  EmulatedLineCode code;
  CHECK_EQ(words(code.encode(bytes("C1 73"))), words(bytes("7E C1 73 47 0F 7E")));
  const std::vector<Bytes> frames = code.decode(bytes("AA 7E 7E C1 93 47 0F 7E 7E C1 10 7E 00 47 0F 7E 7E C1"));
  CHECK_EQ(frames.size(), std::size_t{2});
  CHECK_EQ(words(frames[0]), words(bytes("C1 93")));
  CHECK_EQ(words(frames[1]), words(bytes("C1 10 7E 00")));
  CHECK_EQ(code.decode(bytes("11 47 0F 7E")).size(), std::size_t{1});
}

TEST(sdlc_station_connects_and_disconnects) {
  StationTest t;
  // XID, RR before the connection, SNRM, RR, TEST and DISC.
  t.expect("C1 BF", "C1 BF 02 00 05 D1 23 45");
  t.expect("C1 11", "C1 1F");
  CHECK(t.station->state() == LinkState::Connecting);
  t.expect("C1 93", "C1 73");
  CHECK(t.station->state() == LinkState::Open);
  t.expect("C1 11", "C1 11");
  t.expect("C1 F3 01 02 03", "C1 F3 01 02 03");
  // A frame for a different station gets no answer.
  t.expect("C2 11", "");
  t.expect("C1 53", "C1 73");
  CHECK(t.station->state() == LinkState::Connecting);
  t.expect("C1 53", "C1 1F");
}

TEST(sdlc_station_receives_numbered_frames) {
  StationTest t;
  t.command("C1 93");
  // Two frames. The second one has the poll bit, and the answer tells that
  // the station has the two.
  t.expect("C1 00 AA", "");
  t.expect("C1 12 BB", "C1 51");
  CHECK_EQ(t.parts.size(), std::size_t{2});
  // Frame 2 does not arrive. The station asks for it again.
  t.expect("C1 16 DD", "C1 51");
  CHECK_EQ(t.parts.size(), std::size_t{2});
  t.expect("C1 04 CC", "");
  t.expect("C1 16 DD", "C1 91");
  CHECK_EQ(t.parts.size(), std::size_t{4});
}

TEST(sdlc_station_sends_after_a_poll) {
  SdlcLink::Options options = station_options();
  options.window = 2;
  StationTest t(options);
  t.command("C1 93");
  for (const char* const part : {"A1", "A2", "A3"}) {
    t.station->send(bytes(part));
  }
  CHECK(t.line->output.empty());
  CHECK_EQ(t.command("C1 11"), words(bytes("C1 00 A1")) + " | " + words(bytes("C1 12 A2")));
  // The host has only the first frame. The station sends the second one again.
  CHECK_EQ(t.command("C1 31"), words(bytes("C1 02 A2")) + " | " + words(bytes("C1 14 A3")));
  // The host is busy. It has all frames, and then it is ready.
  t.expect("C1 75", "C1 11");
  t.expect("C1 71", "C1 11");
  // An acknowledgement of a frame that does not exist is an error.
  t.expect("C1 D1", "C1 97 D1 06 08");
  // The station does not know this command.
  t.expect("C1 17", "C1 97 07 06 01");
}

TEST(sdlc_counts_start_again_after_seven) {
  StationTest t;
  t.command("C1 93");
  for (int i = 0; i < 20; ++i) {
    t.station->send({static_cast<std::uint8_t>(i)});
    const Bytes poll{0xc1, static_cast<std::uint8_t>((i % 8) << 5 | 0x11)};
    const Bytes expected{0xc1, static_cast<std::uint8_t>((i % 8) << 1 | 0x10), static_cast<std::uint8_t>(i)};
    CHECK_EQ(t.command(words(poll)), words(expected));
  }
}

TEST(sdlc_station_finds_the_loss_of_the_line) {
  StationTest t;
  t.command("C1 93");
  t.line->fail();
  t.station->poll();
  CHECK_EQ(t.station->error(), "The line has an error.");
  SdlcLink::Options options = station_options();
  options.idle_limit = std::chrono::seconds(-1);
  StationTest idle(options);
  idle.command("C1 93");
  CHECK(idle.station->state() == LinkState::Failed);
}

TEST(sdlc_carries_a_session_to_the_control_point) {
  auto memory = std::make_unique<MemoryLine>();
  MemoryLine& line = *memory;
  StartStopCode code;
  const auto node = std::make_shared<Node>(
      std::make_unique<SdlcLink>(std::move(memory), std::make_unique<StartStopCode>(), SdlcLink::Options{}));
  node->open();
  const auto command = [&](const std::string& text) {
    append(line.input, code.encode(bytes(text)));
    node->run();
    return code.decode(std::exchange(line.output, {}));
  };
  command("C1 93");
  command("C1 10 2D 00 00 00 00 01 6B 80 00 11 01 01");
  const std::vector<Bytes> answer = command("C1 11");
  CHECK_EQ(answer.size(), std::size_t{1});
  CHECK_EQ(words(answer[0]), words(bytes("C1 30 2D 00 00 00 00 01 EB 80 00 11 01 40 40 40 40 40 40 40 40")));
}

TEST(sdlc_station_for_5250_devices_has_its_own_identification) {
  SdlcLink::Options options;
  options.identity = {NodeType::Type1, 0x045, 0xc1};
  options.maximum = 261;
  StationTest t(options);
  // SA21-9247, section 2: the type 1, 20 bytes, no segments, and 261 bytes
  // as the longest information field.
  t.expect("C1 BF", "C1 BF 11 14 04 50 00 C1 00 00 00 30 01 05 00 00 00 00 00 00 00 00");
}
