// SPDX-License-Identifier: AGPL-3.0-only
// Tests for AnyNet. The bytes have the form of the public specification C522
// of X/Open, "XMPTN: Data Formats", chapters 3, 4, 5 and 8.
#include "openpcomm/sna_anynet.h"

#include <deque>

#include "openpcomm/sna_bind.h"
#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using namespace std::chrono_literals;
using test::bytes;
using test::words;

namespace {

/// A connection without a network.
class MemoryStream : public Link {
 public:
  /// The part that the test keeps after the end of the object.
  struct Ends {
    Bytes input, output;
    std::string error;
    std::size_t unsent = 0;
    bool closed = false, finished = false;
  };
  explicit MemoryStream(std::shared_ptr<Ends> ends) : ends_(std::move(ends)) { set_state(LinkState::Open); }
  void open() override {}
  void close() override { ends_->closed = true; }
  Bytes poll() override {
    if (!ends_->error.empty()) {
      set_state(LinkState::Failed, ends_->error);
    }
    return std::exchange(ends_->input, {});
  }
  void send(ByteView data) override { append(ends_->output, data); }
  std::size_t unsent() const override { return ends_->unsent; }
  void finish() override { ends_->finished = true; }

 private:
  std::shared_ptr<Ends> ends_;
};

/// The TCP port of the tests.
class MemoryStreams : public StreamPort {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  std::vector<std::unique_ptr<Link>> poll() override { return std::exchange(accepted, {}); }
  std::unique_ptr<Link> connect() override { return std::make_unique<MemoryStream>(add()); }
  Route route() const override { return {{10, 0, 0, 5}, {10, 0, 0, 1}}; }
  std::shared_ptr<MemoryStream::Ends> add() { return ends.emplace_back(std::make_shared<MemoryStream::Ends>()); }

  std::vector<std::unique_ptr<Link>> accepted;
  std::vector<std::shared_ptr<MemoryStream::Ends>> ends;
};

/// The UDP port of the tests.
class MemoryDatagrams : public DatagramPort {
 public:
  void open() override { set_state(LinkState::Open); }
  void close() override { set_state(LinkState::Closed); }
  std::vector<Datagram> poll() override { return std::exchange(input, {}); }
  void send(int port, ByteView data) override { output.push_back({port, Bytes(data.begin(), data.end())}); }

  std::vector<Datagram> input;
  std::deque<Datagram> output;
};

struct AnyNetTest {
  AnyNetTest() {
    auto memory_streams = std::make_unique<MemoryStreams>();
    auto memory_datagrams = std::make_unique<MemoryDatagrams>();
    streams = memory_streams.get();
    datagrams = memory_datagrams.get();
    AnyNetCarrier::Options options;
    options.instance = 0x01020304;
    options.now = [this] { return now; };
    carrier = std::make_unique<AnyNetCarrier>(std::move(memory_streams), std::move(memory_datagrams), options);
    carrier->open();
    run();
  }
  void run() {
    for (Unit& unit : carrier->poll()) {
      units.push_back(std::move(unit));
    }
  }
  /// Send bytes of the host on a connection.
  void receive(std::size_t stream, const std::string& text) {
    append(streams->ends[stream]->input, bytes(text));
    run();
  }
  /// Return the bytes that went on a connection.
  std::string sent(std::size_t stream) { return words(std::exchange(streams->ends[stream]->output, {})); }
  /// Send a datagram of the host.
  void datagram(const std::string& text) {
    datagrams->input.push_back({397, bytes(text)});
    run();
  }
  /// Return the next datagram.
  std::string next() {
    if (datagrams->output.empty()) {
      return "";
    }
    CHECK_EQ(datagrams->output.front().port, 397);
    const std::string out = words(datagrams->output.front().data);
    datagrams->output.pop_front();
    return out;
  }
  /// Return the next message for the owner of the session.
  Unit unit() {
    CHECK(!units.empty());
    Unit out = units.empty() ? Unit{} : units.front();
    if (!units.empty()) {
      units.pop_front();
    }
    return out;
  }
  /// Start a session of this side, and accept it.
  void start();

  AnyNetCarrier::Clock::time_point now = AnyNetCarrier::Clock::time_point{} + 1h;
  MemoryStreams* streams;
  MemoryDatagrams* datagrams;
  std::unique_ptr<AnyNetCarrier> carrier;
  std::deque<Unit> units;
  SessionAddress address;
};

/// Return the BIND of the tests, with fixed pacing or with adaptive pacing.
PeerBind make_bind() {
  PeerBind bind;
  bind.primary = "NET.PC";
  bind.secondary = "NET.HOST";
  bind.mode = bind.class_of_service = "#INTER";
  bind.adaptive = true;
  bind.procedure = {{1, 2, 3, 4, 5, 6, 7, 8}, "NET.PC"};
  return bind;
}

const std::string kHost = "0B 01 09 D5 C5 E3 4B C8 D6 E2 E3 01 ", kOwn = "0B 01 07 D5 C5 E3 4B D7 C3 01 ";
const std::string kSuffix = "09 01 02 03 04 00 00 00 01 ";
const std::string kRequirements = "0F 00 00 10 05 00 00 00 5F 00 00 00 5F 20 00 ";

/// Return a field with its length.
std::string field(const std::string& start, const Bytes& data) {
  Bytes size;
  append16(size, static_cast<int>(data.size() + 4));
  return start + " " + words(size) + " " + words(data) + " ";
}
/// Return a command with its two lengths.
std::string command(const std::string& type, const std::string& text, const std::string& data = "") {
  const std::size_t size = bytes(text).size() + 4;
  Bytes record, length;
  append32(record, static_cast<std::uint32_t>(size + 4 + bytes(data).size()));
  append16(length, static_cast<int>(size));
  return words(record) + " " + type + " " + words(length) + " " + text + data;
}

Unit bind_request(SessionAddress address) {
  Unit unit = make_request(address, Category::Session, make_bind().encode());
  unit.sequence = 1;
  return unit;
}
/// Return the accepted connection of start().
std::string accepted() {
  Bytes data = bytes("00 01 EB 80 00");
  append(data, make_bind().encode_response(make_bind().encode()));
  return command("80 8A", "10 " + kHost + kOwn + kSuffix + kRequirements + field("0A 02", data) + "1A 00 00 05 84 ");
}

void AnyNetTest::start() {
  address = carrier->new_address();
  carrier->send(bind_request(address));
  run();
  sent(0);
  receive(0, accepted());
  CHECK(unit().response);
}

}  // namespace

TEST(anynet_starts_a_connection_with_the_bind) {
  AnyNetTest test;
  CHECK(test.carrier->state() == LinkState::Open);
  const SessionAddress address = test.carrier->new_address();
  test.carrier->send(bind_request(address));
  Bytes data = bytes("00 01 6B 80 00");
  append(data, make_bind().encode());
  CHECK_EQ(test.sent(0), words(bytes(command(
                             "80 0A", "10 " + kHost + kOwn + kSuffix + kRequirements +
                                          "05 08 00 0C 03 07 23 49 4E 54 45 52 " + field("0A 02", data) +
                                          "18 00 00 05 01 19 0A 00 0A 00 01 03 10 20 83 1A 00 00 05 84 "
                                          "1C 00 00 08 01 02 03 04 "))));
  // The answer can come in parts.
  const Bytes answer = bytes(accepted());
  test.receive(0, words(Bytes(answer.begin(), answer.begin() + 50)));
  CHECK(test.units.empty());
  test.receive(0, words(Bytes(answer.begin() + 50, answer.end())));
  const Unit response = test.unit();
  CHECK(response.address == address && response.response && !response.exception);
  CHECK_EQ(response.sequence, 1);
  CHECK_EQ(response.data[0], 0x31);
}

TEST(anynet_sends_data_without_pacing) {
  AnyNetTest test;
  test.start();
  Unit data = make_request(test.address, Category::Data, bytes("C1 C2"));
  data.sequence = 2;
  data.pacing = true;
  test.streams->ends[0]->unsent = 10;
  test.carrier->send(data);
  // The indicator X'01' in the second byte of the header does not go.
  CHECK_EQ(test.sent(0), words(bytes("00 00 00 0C 00 00 02 03 80 00 C1 C2")));
  // The program can send more when TCP accepted the data.
  test.run();
  CHECK(test.units.empty());
  test.streams->ends[0]->unsent = 0;
  test.run();
  const Unit permission = test.unit();
  CHECK(permission.response && permission.pacing && permission.address == test.address);
  CHECK_EQ(words(permission.data), "00 00 10");
  // The permission of this side does not go.
  Unit own = permission;
  test.carrier->send(own);
  CHECK_EQ(test.sent(0), "");
  // Two segments make one message.
  test.receive(0, "00 00 00 0B 20 00 07 03 80 00 C1 00 00 00 07 00 C2 C3");
  const Unit joined = test.unit();
  CHECK_EQ(joined.sequence, 7);
  CHECK_EQ(words(joined.data), "c1 c2 c3");
  CHECK(!joined.expedited);
}

TEST(anynet_sends_expedited_data_two_times) {
  AnyNetTest test;
  test.start();
  Unit signal = make_request(test.address, Category::DataFlow, bytes("C9 00 01 00 01"));
  signal.expedited = true;
  signal.sequence = 5;
  test.carrier->send(signal);
  CHECK_EQ(test.sent(0), words(bytes("00 00 00 0F 01 00 05 4B 80 00 C9 00 01 00 01")));
  test.carrier->send(signal);
  test.sent(0);
  // The host answers only the first one.
  test.receive(0, "00 00 00 05 03");
  test.now += 3s;
  test.run();
  const std::string message = command("83 02", "00 01 " + kOwn + kSuffix, "01 00 05 4B 80 00 C9 00 01 00 01");
  CHECK_EQ(test.next(), words(bytes(message)));
  CHECK_EQ(test.next(), "");
  test.now += 10s;
  test.run();
  CHECK_EQ(test.next(), words(bytes(message)));
  test.datagram(command("83 82", "00 01 " + kOwn + kSuffix));
  test.now += 10s;
  test.run();
  CHECK_EQ(test.next(), "");
}

TEST(anynet_uses_expedited_data_one_time) {
  AnyNetTest test;
  test.start();
  // The datagram is faster than the connection.
  const std::string data = "01 00 05 4B 80 00 C9 00 01 00 01";
  test.datagram(command("83 02", "00 00 " + kOwn + kSuffix, data));
  CHECK_EQ(test.next(), words(bytes(command("83 82", "00 00 " + kOwn + kSuffix))));
  const Unit signal = test.unit();
  CHECK(signal.expedited);
  CHECK_EQ(words(signal.data), "c9 00 01 00 01");
  test.receive(0, "00 00 00 0F " + data);
  CHECK_EQ(test.sent(0), words(bytes("00 00 00 05 03")));
  CHECK(test.units.empty());
  // The next one comes first on the connection.
  test.receive(0, "00 00 00 0F " + data);
  CHECK(test.unit().expedited);
  test.datagram(command("83 02", "00 01 " + kOwn + kSuffix, data));
  CHECK_EQ(test.next(), words(bytes(command("83 82", "00 01 " + kOwn + kSuffix))));
  CHECK(test.units.empty());
}

TEST(anynet_ends_a_session_with_a_datagram) {
  AnyNetTest test;
  test.start();
  test.carrier->send(make_request(test.address, Category::Session, bytes("32 01")));
  CHECK_EQ(test.sent(0), "");
  CHECK_EQ(test.next(), words(bytes(command("83 02", "00 00 " + kOwn + kSuffix, "10 00 00 6B 80 00 32 01"))));
  test.datagram(command("83 82", "00 00 " + kOwn + kSuffix));
  const Unit response = test.unit();
  CHECK(response.response && response.address == test.address);
  CHECK_EQ(words(response.data), "32");
  CHECK(test.streams->ends[0]->closed);
}

TEST(anynet_accepts_the_end_of_the_host) {
  AnyNetTest test;
  test.start();
  const std::string end = command("83 02", "00 00 " + kOwn + kSuffix, "10 00 00 6B 80 00 32 01");
  test.datagram(end);
  const Unit request = test.unit();
  CHECK_EQ(words(request.data), "32 01");
  CHECK_EQ(test.next(), "");
  test.carrier->send(request.make_response());
  const std::string answer = words(bytes(command("83 82", "00 00 " + kOwn + kSuffix)));
  CHECK_EQ(test.next(), answer);
  CHECK(test.streams->ends[0]->closed);
  // The answer was lost.
  test.datagram(end);
  CHECK_EQ(test.next(), answer);
  CHECK(test.units.empty());
}

TEST(anynet_accepts_a_session_of_the_host) {
  AnyNetTest test;
  const auto connect = [&](const std::string& suffix) {
    test.streams->accepted.push_back(std::make_unique<MemoryStream>(test.streams->add()));
    Bytes data = bytes("00 01 6B 80 00");
    append(data, make_bind().encode());
    test.receive(test.streams->ends.size() - 1,
                 command("80 0A", "08 " + kOwn + kHost + suffix + kRequirements + "05 08 00 06 01 01 " +
                                      field("0A 02", data) + "18 00 00 05 01 19 0A 00 0A 00 01 03 10 20 83 "
                                      "1A 00 00 05 84 1C 00 00 06 55 66 "));
  };
  connect("03 AA BB ");
  const Unit bind = test.unit();
  CHECK(bind.address == (SessionAddress{1, 1, false}));
  CHECK_EQ(words(bind.data), words(make_bind().encode()));
  test.carrier->send(bind.make_response());
  CHECK_EQ(test.sent(0),
           words(bytes(command("80 8A", "10 " + kOwn + kHost + "03 AA BB " + kRequirements +
                                            "05 08 00 06 01 01 0A 02 00 0A 00 01 EB 80 00 31 18 00 00 05 01 "
                                            "19 0A 00 0A 00 01 03 10 20 83 1A 00 00 05 84 "))));
  test.receive(0, "00 00 00 0B 00 00 01 03 80 00 C1");
  CHECK_EQ(words(test.unit().data), "c1");
  // A refused session has the cause X'0007', and the response of the unit.
  connect("03 AA BC ");
  const Unit second = test.unit();
  CHECK(second.address == (SessionAddress{2, 1, false}));
  // An UNBIND with the sense data has the same effect as this response.
  test.carrier->send(make_request(second.address, Category::Session, bytes("32 FE 08 35 00 06")));
  CHECK_EQ(test.sent(1),
           words(bytes(command("80 EA", "10 " + kOwn + kHost + "03 AA BC " + kRequirements +
                                            "05 08 00 06 01 01 0A 02 00 0E 00 01 EF 90 00 08 35 00 06 31 18 00 00 05 01 "
                                            "19 0A 00 0A 00 01 03 10 20 83 1A 00 00 05 84 "
                                            "F0 00 00 17 00 80 00 07 00 00 00 00 " + kOwn + "01 "))));
  CHECK(test.streams->ends[1]->finished);
}

TEST(anynet_tells_why_there_is_no_session) {
  // The host does not know the unit. The data is the BIND.
  AnyNetTest refused;
  refused.carrier->send(bind_request(refused.carrier->new_address()));
  refused.receive(0, command("80 CA", "10 " + kHost + kOwn + kSuffix + kRequirements + "0A 02 00 0A 00 01 6B 80 00 31 " +
                                          "F0 00 00 19 00 80 00 02 80 00 00 05 " + kHost + "01 "));
  const Unit response = refused.unit();
  CHECK(response.response && response.exception);
  CHECK_EQ(*response.sense, std::uint32_t{kUnknownLu});
  CHECK(refused.carrier->state() == LinkState::Open);
  // The first connection tells the error of the network.
  AnyNetTest failed;
  failed.carrier->send(bind_request(failed.carrier->new_address()));
  failed.streams->ends[0]->error = "The host refused the connection.";
  failed.run();
  CHECK(failed.carrier->state() == LinkState::Failed);
  CHECK_EQ(failed.carrier->error(), "The host refused the connection.");
  // The loss of the connection ends its session.
  AnyNetTest lost;
  lost.start();
  lost.streams->ends[0]->error = "The connection was lost.";
  lost.run();
  CHECK_EQ(lost.unit().data[0], 0x32);
  CHECK(lost.carrier->state() == LinkState::Open);
}

TEST(anynet_tests_the_host) {
  AnyNetTest test;
  test.start();
  const std::string nodes = "02 01 05 0A 00 00 05 03 01 8D 02 01 05 0A 00 00 01 03 01 8D ";
  test.now += 60s;
  test.run();
  CHECK_EQ(test.next(), words(bytes(command("84 00", nodes))));
  test.datagram(command("84 80", nodes));
  test.now += 10s;
  test.run();
  CHECK_EQ(test.next(), "");
  // This node answers a test of the host.
  test.datagram(command("84 00", nodes));
  CHECK_EQ(test.next(), words(bytes(command("84 80", nodes))));
  test.now += 60s;
  for (int i = 0; i < 5; ++i) {
    test.run();
    CHECK_EQ(test.next(), words(bytes(command("84 00", nodes))));
    test.now += 10s;
  }
  test.run();
  CHECK_EQ(test.carrier->error(), "The host does not answer.");
}
