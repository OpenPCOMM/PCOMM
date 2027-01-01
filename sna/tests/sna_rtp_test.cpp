// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the transport protocol of High-Performance Routing. The bytes
// have the form of chapter 2 of the public manual GA27-3136-20.
#include <algorithm>
#include <cstdio>
#include <map>
#include <random>

#include "openpcomm/sna_rtp.h"
#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using namespace openpcomm::sna::rtp;
using namespace std::chrono_literals;
using test::bytes;
using test::words;

namespace {

const Clock::time_point kStart = Clock::time_point{} + 1h;

const Endpoint kOne{"NET.PC", {0x81}, 0x01020304}, kTwo{"NET.HOST", {0xd0, 0x00}, 0x11121314};

Connection make_first() {
  Connection::Options options;
  options.id = 0x1122334455667788;
  options.source = kOne;
  return {options, make_setup(bytes("00 C3 D7 E2 E5 C3 D4 C7"), kTwo), Segment::make(SegmentType::Switching, bytes("00 00"))};
}

Connection make_second(const Packet& first, std::uint32_t capacity = 10000) {
  Connection::Options options;
  options.id = 0x2233445566778899;
  options.source = kTwo;
  options.capacity = capacity;
  return {options, first};
}

/// Return the packets of a connection in the notation of the scripts.
std::vector<std::string> sent(Connection& from, Clock::time_point now) {
  std::vector<std::string> out;
  for (const auto& packet : from.poll(now)) {
    out.push_back(words(packet.data));
  }
  return out;
}

/// Give all packets of a side to the other one.
std::vector<Bytes> move(Connection& from, Connection& to, Clock::time_point now) {
  std::vector<Bytes> out;
  for (const auto& packet : from.poll(now)) {
    for (Bytes& message : to.receive(*Packet::decode(packet.data), Rate::Action::Normal, now)) {
      out.push_back(std::move(message));
    }
  }
  return out;
}

/// A path with a speed, a delay and errors.
struct Path {
  double speed = 2000;     // Kbps
  Microseconds delay = 20ms;
  double loss = 0;         // The part of the packets that disappears.
  Microseconds jitter{0};  // The packets can arrive in a different order.
  Clock::time_point free{};
  std::multimap<Clock::time_point, Bytes> packets;
  std::mt19937 random{1};

  void put(const Bytes& data, Clock::time_point now) {
    const auto chance = [&] { return std::uniform_real_distribution<>(0, 1)(random); };
    free = std::max(free, now) + Microseconds(static_cast<std::int64_t>(static_cast<double>(data.size()) * 8000 / speed));
    if (chance() >= loss) {
      packets.emplace(free + delay + Microseconds(static_cast<std::int64_t>(chance() * static_cast<double>(jitter.count()))), data);
    }
  }
};

/// Send messages on a path, and return the time in seconds.
/// @param there  The path of the messages.
/// @param back   The path of the answers.
/// @param count  The number of messages with 3000 bytes.
double simulate(Path there, Path back, int count) {
  Connection::Options options;
  options.id = 1;
  options.source = kOne;
  options.capacity = static_cast<std::uint32_t>(there.speed);
  Connection one(options, make_setup(bytes("00 D9"), kTwo), Segment::make(SegmentType::Switching, bytes("00 00")));
  std::optional<Connection> two;
  for (int i = 0; i < count; ++i) {
    Bytes message(3000);
    std::ranges::generate(message, [n = i]() mutable { return static_cast<std::uint8_t>(n++); });
    one.send(message);
  }
  int arrived = 0;
  Clock::time_point now = kStart;
  for (; arrived < count && now < kStart + 10min; now += 5ms) {
    for (auto& packet : one.poll(now)) {
      there.put(packet.data, now);
    }
    while (!there.packets.empty() && there.packets.begin()->first <= now) {
      const Packet packet = *Packet::decode(there.packets.begin()->second);
      there.packets.erase(there.packets.begin());
      if (!two) {
        two.emplace(make_second(packet, options.capacity));
      }
      for (const Bytes& message : two->receive(packet, Rate::Action::Normal, now)) {
        CHECK_EQ(message.size(), std::size_t{3000});
        CHECK_EQ(static_cast<int>(message[0]), arrived & 0xff);
        ++arrived;
      }
    }
    if (two) {
      for (auto& packet : two->poll(now)) {
        back.put(packet.data, now);
      }
    }
    while (!back.packets.empty() && back.packets.begin()->first <= now) {
      one.receive(*Packet::decode(back.packets.begin()->second), Rate::Action::Normal, now);
      back.packets.erase(back.packets.begin());
    }
    CHECK(!one.failed());
  }
  CHECK_EQ(arrived, count);
  return std::chrono::duration<double>(now - kStart).count();
}

}  // namespace

TEST(rtp_starts_a_connection_with_its_first_message) {
  Connection one = make_first();
  CHECK_EQ(sent(one, kStart).size(), std::size_t{0});
  one.send(bytes("5C 00 01 02 03"));
  const auto first = one.poll(kStart);
  CHECK_EQ(first.size(), std::size_t{1});
  CHECK(!first[0].urgent);
  // The identifier of this side, with a setup, a complete message, the
  // question for the status, the address of this side and the segments.
  CHECK_EQ(words(first[0].data),
           words(bytes("91 22 33 44 55 66 77 88 78 0C 00 1D 00 00 00 05 00 00 00 00 "
                       "1A 05 00 00 05 03 D5 C5 E3 00 00 00 04 00 D7 C3 03 26 81 00 06 39 01 02 03 04 00 00 "
                       "0B 0D 01 01 98 00 00 00 0A 28 00 C3 D7 E2 E5 C3 D4 C7 00 00 05 03 D5 C5 E3 00 00 00 "
                       "06 00 C8 D6 E2 E3 00 00 06 39 11 12 13 14 00 00 "
                       "01 14 00 00 05 22 00 00 00 00 03 20 00 00 1F 40 00 00 27 10 00 00 00 78 "
                       "5C 00 01 02 03")));
}

TEST(rtp_answers_with_its_own_identifier) {
  Connection one = make_first();
  one.send(bytes("01 02"));
  const Packet setup = *Packet::decode(one.poll(kStart)[0].data);
  CHECK(*setup.source == kOne);
  CHECK_EQ(words(topic_of(*setup.find(SegmentType::Setup))), words(bytes("00 C3 D7 E2 E5 C3 D4 C7")));
  Connection two = make_second(setup);
  CHECK_EQ(two.receive(setup, Rate::Action::Normal, kStart).size(), std::size_t{1});
  const auto answer = sent(two, kStart + 10ms);
  CHECK_EQ(answer.size(), std::size_t{1});
  // The status, the new identifier, and the limits of the speed.
  CHECK_EQ(answer[0], words(bytes("11 22 33 44 55 66 77 88 00 04 00 12 00 00 00 00 00 00 00 00 "
                                  "05 0E 00 00 00 01 00 00 00 00 00 03 00 00 00 00 00 00 00 00 "
                                  "03 10 00 00 A2 33 44 55 66 77 88 99 "
                                  "05 22 00 00 00 00 03 20 00 00 1F 40 00 00 27 10 00 00 00 78")));
  one.receive(*Packet::decode(bytes(answer[0])), Rate::Action::Normal, kStart + 20ms);
  CHECK(one.round_trip() == 20ms);
  // The next message has the identifier of the other side, and no address.
  one.send(bytes("03"));
  const auto next = sent(one, kStart + 30ms);
  CHECK_EQ(next.size(), std::size_t{1});
  CHECK_EQ(next[0].substr(0, 59), words(bytes("22 33 44 55 66 77 88 99 38 04 00 0D 00 00 00 01 00 00 00 03")));
  CHECK_EQ(two.receive(*Packet::decode(bytes(next[0])), Rate::Action::Normal, kStart).size(), std::size_t{1});
  // The other side does not send its identifier again.
  two.send(bytes("09"));
  CHECK(Packet::decode(two.poll(kStart + 40ms)[0].data)->find(SegmentType::Identifier) == nullptr);
}

TEST(rtp_tells_which_data_is_missing) {
  // The example of the manual: the receiver has the bytes before 10, and
  // then a message with ten bytes arrives with the number 21.
  Connection one = make_first();
  one.send(Bytes(9));
  const Packet setup = *Packet::decode(one.poll(kStart)[0].data);
  Connection two = make_second(setup);
  two.receive(setup, Rate::Action::Normal, kStart);
  move(two, one, kStart + 10ms);
  one.send(Bytes(10, 1));
  one.send(Bytes(10, 2));
  auto packets = one.poll(kStart + 20ms);
  CHECK_EQ(packets.size(), std::size_t{2});
  const Packet second = *Packet::decode(packets[1].data);
  CHECK_EQ(second.sequence, 21U);
  CHECK_EQ(two.receive(second, Rate::Action::Normal, kStart + 30ms).size(), std::size_t{0});
  const Packet answer = *Packet::decode(two.poll(kStart + 40ms)[0].data);
  CHECK_EQ(words(answer.find(SegmentType::Status)->data),
           words(bytes("07 0E 80 01 00 02 00 00 00 00 00 0A 00 00 00 00 00 00 00 00 00 00 00 15 00 00 00 20")));
  // Only the missing message goes again.
  one.receive(answer, Rate::Action::Normal, kStart + 50ms);
  packets = one.poll(kStart + 60ms);
  CHECK_EQ(packets.size(), std::size_t{1});
  const Packet again = *Packet::decode(packets[0].data);
  CHECK_EQ(again.sequence, 10U);
  CHECK_EQ(two.receive(again, Rate::Action::Normal, kStart + 70ms).size(), std::size_t{2});
}

TEST(rtp_asks_again_and_then_fails) {
  Connection one = make_first();
  one.send(bytes("01"));
  Clock::time_point now = kStart;
  int count = 0;
  for (; now < kStart + 60s && !one.failed(); now += 50ms) {
    count += static_cast<int>(one.poll(now).size());
  }
  CHECK(one.failed());
  CHECK_EQ(count, 7);
  // 1, 2 and then five times 4 seconds.
  CHECK(now - kStart >= 23s && now - kStart < 24s);
}

TEST(rtp_ends_with_signals) {
  Connection one = make_first();
  one.send(bytes("01"));
  const Packet setup = *Packet::decode(one.poll(kStart)[0].data);
  Connection two = make_second(setup);
  two.receive(setup, Rate::Action::Normal, kStart);
  move(two, one, kStart + 10ms);
  two.send(Signal::AsksEnd);
  const auto question = two.poll(kStart + 20ms);
  CHECK(question[0].urgent);
  const Packet packet = *Packet::decode(question[0].data);
  CHECK(packet.asks_status && packet.at_once);
  CHECK_EQ(words(packet.find(SegmentType::Signal)->data), words(bytes("01 0F 00 01")));
  one.receive(packet, Rate::Action::Normal, kStart + 30ms);
  CHECK(one.take_signal() == Signal::AsksEnd);
  one.send(Signal::Accepts, true);
  move(one, two, kStart + 40ms);
  CHECK(two.take_signal() == Signal::Accepts);
  CHECK(two.ended());
  move(two, one, kStart + 50ms);
  CHECK(one.ended());
}

TEST(rtp_measures_the_delay_of_the_path) {
  RateReceiver receiver;
  receiver.set_limits(1ms, 10ms);
  Clock::time_point now = kStart;
  // The program does not count its own time, which is 60 ms.
  CHECK(receiver.on_request(100ms, now) == Rate::Action::Normal);
  CHECK(receiver.on_request(100ms, now += 140ms) == Rate::Action::Normal);
  CHECK(receiver.on_request(100ms, now += 125ms) == Rate::Action::Restraint);
  CHECK(receiver.on_request(100ms, now += 130ms) == Rate::Action::Slowdown1);
  CHECK(receiver.on_request(100ms, now += 100ms) == Rate::Action::Normal);
  CHECK(receiver.on_request(100ms, now += 1s) == Rate::Action::Critical);
  receiver.warn(Rate::Action::Slowdown2);
  CHECK(receiver.on_request(100ms, now += 100ms) == Rate::Action::Slowdown2);
}

TEST(rtp_uses_the_path_well) {
  // 400 messages of 3000 bytes need 4.8 seconds at 2000 Kbps.
  const double good = simulate({}, {}, 400);
  Path bad;
  bad.loss = 0.02;
  bad.jitter = 15ms;
  const double lossy = simulate(bad, bad, 400);
  std::printf("  rtp: 1.2 MB on 2000 Kbps with 40 ms: %.1f s, with 2 %% loss and a changed order: %.1f s\n", good, lossy);
  CHECK(good < 7);
  CHECK(lossy < 25);
}
