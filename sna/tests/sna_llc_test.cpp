// SPDX-License-Identifier: AGPL-3.0-only
// Tests for SNA on a local network. The control fields come from the public
// manual GA27-3136, figures 1-5, 1-6 and 1-10.
#include "openpcomm/sna_llc.h"

#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::words;
using std::chrono::milliseconds;

namespace {

const std::string kHost = "40 00 00 00 00 01", kOwn = "02 00 00 00 00 05";

/// An adapter without a network.
class MemoryPort : public FramePort {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  std::vector<Bytes> poll() override { return std::exchange(input, {}); }
  void send(ByteView frame) override { output.emplace_back(frame.begin(), frame.end()); }
  MacAddress address() const override { return *read_mac_address("020000000005"); }

  std::vector<Bytes> input;
  std::vector<Bytes> output;
};

/// A connection and the host on its network. The time goes on only if a test
/// tells it.
struct LlcTest {
  LlcTest() {
    LlcLink::Options options;
    options.host = *read_mac_address("40:00:00:00:00:01");
    options.identity.number = 0x12345;
    options.window = 2;
    options.now = [this] { return now; };
    auto memory = std::make_unique<MemoryPort>();
    port = memory.get();
    link = std::make_unique<LlcLink>(std::move(memory), options);
    link->open();
  }
  /// Let the link work.
  /// @return The frames from the service access points on, without the fill bytes.
  std::string run() {
    for (Bytes& part : link->poll()) {
      parts.push_back(std::move(part));
    }
    std::string out;
    for (const Bytes& frame : std::exchange(port->output, {})) {
      CHECK(frame.size() >= 60);
      CHECK_EQ(words(ByteView(frame).first(12)), words(bytes(kHost + " " + kOwn)));
      out += (out.empty() ? "" : " | ") + words(ByteView(frame).subspan(14, static_cast<std::size_t>(read16(frame, 12))));
    }
    return out;
  }
  /// Send a frame of the host.
  /// @param text  The bytes from the service access points on.
  std::string command(const std::string& text) {
    const Bytes body = bytes(text);
    Bytes frame = bytes(kOwn + " " + kHost);
    append16(frame, static_cast<int>(body.size()));
    append(frame, body);
    frame.resize(std::max<std::size_t>(frame.size(), 60));
    port->input.push_back(frame);
    return run();
  }
  /// Let the time go on.
  std::string wait(milliseconds time) {
    now += time;
    return run();
  }
  /// Do the steps until the host is connected.
  void connect() {
    run();
    command("00 01 F3");
    command("04 04 7F");
    CHECK(link->state() == LinkState::Open);
  }
  void expect(const std::string& actual, const std::string& answer) { CHECK_EQ(actual, words(bytes(answer))); }

  LlcLink::Clock::time_point now{};
  MemoryPort* port;
  std::unique_ptr<LlcLink> link;
  std::vector<Bytes> parts;
};

}  // namespace

TEST(llc_reads_the_address_of_an_adapter) {
  CHECK_EQ(to_text(*read_mac_address("40-00-00-00-00-0a")), "40:00:00:00:00:0A");
  CHECK_EQ(to_text(*read_mac_address("4000.0000.000A")), "40:00:00:00:00:0A");
  CHECK(!read_mac_address("40000000000"));
  CHECK(!read_mac_address("4000000000011"));
  CHECK(!read_mac_address("4000000000g1"));
  CHECK_EQ(to_text(reverse_bits(*read_mac_address("400037451088"))), "02:00:EC:A2:08:11");
}

TEST(llc_connects_when_the_host_answers) {
  LlcTest t;
  // TEST to the null service access point, then XID without data.
  t.expect(t.run(), "00 04 F3");
  t.expect(t.command("04 01 F3"), "04 04 BF");
  CHECK_EQ(t.command("04 05 BF"), "");
  // The host asks for the identification, and connects with SABME.
  t.expect(t.command("04 04 BF"), "04 05 BF 02 00 05 D1 23 45");
  t.expect(t.command("04 04 7F"), "04 05 73");
  CHECK(t.link->state() == LinkState::Open);
  // DISC ends the connection.
  t.expect(t.command("04 04 53"), "04 05 73");
  CHECK(t.link->state() == LinkState::Failed);
}

TEST(llc_tells_that_the_host_is_not_there) {
  LlcTest t;
  for (int i = 0; i < 10; ++i) {
    t.expect(t.run(), "00 04 F3");
    CHECK_EQ(t.wait(milliseconds(999)), "");
    t.now += milliseconds(1);
  }
  CHECK_EQ(t.run(), "");
  CHECK_EQ(t.link->error(), "The host is not on the local network.");
}

TEST(llc_sends_and_receives_numbered_frames) {
  LlcTest t;
  t.connect();
  // The answer to the data goes with the next frame of this side.
  t.expect(t.command("04 04 00 00 2D 00"), "04 05 01 02");
  CHECK_EQ(t.parts.size(), std::size_t{1});
  CHECK_EQ(words(t.parts[0]), "2d 00");
  t.link->send(bytes("C1"));
  t.link->send(bytes("C2"));
  t.link->send(bytes("C3"));
  // The window has two frames.
  CHECK_EQ(t.run(), "04 04 00 02 c1 | 04 04 02 02 c2");
  t.expect(t.command("04 05 01 02"), "04 04 04 02 C3");
  CHECK_EQ(t.command("04 05 01 06"), "");
  // The host is not ready, then it is ready again.
  CHECK_EQ(t.command("04 05 05 06"), "");
  t.link->send(bytes("C4"));
  CHECK_EQ(t.run(), "");
  t.expect(t.command("04 05 01 06"), "04 04 06 02 C4");
}

TEST(llc_sends_lost_frames_again) {
  LlcTest t;
  t.connect();
  t.link->send(bytes("C1"));
  t.link->send(bytes("C2"));
  t.run();
  // The host did not get the first frame.
  CHECK_EQ(t.command("04 05 09 00"), "04 04 00 00 c1 | 04 04 02 00 c2");
  // The host does not answer. This side asks for its state.
  t.expect(t.wait(milliseconds(1000)), "04 04 01 01");
  CHECK_EQ(t.wait(milliseconds(500)), "");
  // The host has the first frame.
  t.expect(t.command("04 05 01 03"), "04 04 02 00 C2");
  CHECK_EQ(t.command("04 05 01 04"), "");
}

TEST(llc_asks_for_lost_frames_one_time) {
  LlcTest t;
  t.connect();
  t.expect(t.command("04 04 02 00 C2"), "04 05 09 00");
  CHECK_EQ(t.command("04 04 04 00 C3"), "");
  CHECK_EQ(t.parts.size(), std::size_t{0});
  t.expect(t.command("04 04 00 00 C1"), "04 05 01 02");
  t.expect(t.command("04 04 02 01 C2"), "04 05 01 05");
  CHECK_EQ(t.parts.size(), std::size_t{2});
}

TEST(llc_tests_a_quiet_connection) {
  LlcTest t;
  t.connect();
  CHECK_EQ(t.wait(milliseconds(29999)), "");
  t.expect(t.wait(milliseconds(1)), "04 04 01 01");
  CHECK_EQ(t.command("04 05 01 01"), "");
  // The next test gets no answer.
  t.expect(t.wait(milliseconds(30000)), "04 04 01 01");
  for (int i = 1; i < 10; ++i) {
    t.expect(t.wait(milliseconds(1000)), "04 04 01 01");
  }
  CHECK_EQ(t.wait(milliseconds(1000)), "");
  CHECK_EQ(t.link->error(), "The host does not answer.");
}

TEST(llc_ignores_other_frames) {
  LlcTest t;
  t.connect();
  // A different service access point, and the type of a different protocol.
  CHECK_EQ(t.command("08 04 01 01"), "");
  t.port->input.push_back(bytes(kOwn + " " + kHost + " 08 00 04 04 01 01"));
  CHECK_EQ(t.run(), "");
  t.port->input.push_back(bytes(kOwn + " 40 00 00 00 00 02 00 04 04 04 01 01"));
  CHECK_EQ(t.run(), "");
  // A poll gets its answer, and a count that is not possible ends the connection.
  t.expect(t.command("04 04 01 01"), "04 05 01 01");
  t.expect(t.command("04 04 01 0B"), "04 05 97 01 0B 00 00 08");
  CHECK(t.link->state() == LinkState::Failed);
}

TEST(llc_frame_numbers_start_again_after_127) {
  LlcTest t;
  t.connect();
  for (int i = 0; i < 300; ++i) {
    t.link->send(bytes("C1"));
    std::string expected = words(Bytes{4, 4, static_cast<std::uint8_t>(i % 128 * 2), static_cast<std::uint8_t>(i % 128 * 2), 0xc1});
    CHECK_EQ(t.run(), expected);
    Bytes answer{4, 4, static_cast<std::uint8_t>(i % 128 * 2), static_cast<std::uint8_t>((i + 1) % 128 * 2), 0xc2};
    t.command(words(answer));
  }
  CHECK_EQ(t.parts.size(), std::size_t{300});
  CHECK(t.link->state() == LinkState::Open);
}
