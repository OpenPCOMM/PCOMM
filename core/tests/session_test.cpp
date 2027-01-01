// SPDX-License-Identifier: AGPL-3.0-only
// The parts of a session that do not need a script: time, waiting keys and
// the trace.
#include "openpcomm/session3270.h"

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

constexpr Session::Clock::time_point kStart{};

/// Start a TN3270 session and do the option negotiation.
void negotiate(Session3270& session) {
  session.connected(kStart);
  session.receive(bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL "
                        "END-OF-RECORD IAC DO BINARY IAC WILL BINARY"),
                  kStart);
  session.take_output();
}

}  // namespace

TEST(keys_wait_for_the_host) {
  Session3270 session({});
  negotiate(session);
  session.receive(bytes("f5 c3 1d 40 13 IAC EOR"), kStart);
  session.key(Key::Enter);
  session.take_output();
  CHECK(session.info().inhibit == Inhibit::Wait);
  // These keys wait for the next screen.
  session.type(U'x');
  session.key(Key::Enter);
  CHECK_EQ(session.take_output(), Bytes{});
  session.receive(bytes("f5 c3 1d 40 13 IAC EOR"), kStart);
  CHECK_EQ(session.take_output(), bytes("7d 40 c2 11 40 c1 a7 IAC EOR"));
  // Reset removes the waiting keys.
  session.type(U'y');
  session.key(Key::Reset);
  session.receive(bytes("f5 c3 1d 40 13 IAC EOR"), kStart);
  session.key(Key::Enter);
  CHECK_EQ(session.take_output(), bytes("7d 40 c1 IAC EOR"));
}

TEST(keep_alive) {
  using namespace std::chrono_literals;
  Session3270 session({});
  negotiate(session);
  session.set_keep_alive({KeepAlive::Method::NoOperation, 60s});
  CHECK(session.tick(kStart + 59s));
  CHECK_EQ(session.take_output(), Bytes{});
  CHECK(session.tick(kStart + 60s));
  CHECK_EQ(session.take_output(), bytes("IAC NOP"));
  CHECK(session.tick(kStart + 61s));
  CHECK_EQ(session.take_output(), Bytes{});

  session.set_keep_alive({KeepAlive::Method::TimingMark, 60s});
  CHECK(session.tick(kStart + 120s));
  CHECK_EQ(session.take_output(), bytes("IAC DO TIMING-MARK"));
  // The host answers, also if it does not know the option.
  session.receive(bytes("IAC WONT TIMING-MARK"), kStart + 121s);
  CHECK(session.tick(kStart + 181s));
  CHECK_EQ(session.take_output(), bytes("IAC DO TIMING-MARK"));
  // There is no answer. The connection is lost.
  CHECK(!session.tick(kStart + 241s));
}

TEST(disconnected_session_keeps_the_screen) {
  Session3270 session({});
  CHECK(session.info().inhibit == Inhibit::NotConnected);
  negotiate(session);
  session.receive(bytes("f5 c3 \"KEEP\" 13 IAC EOR"), kStart);
  session.disconnected();
  CHECK(session.info().inhibit == Inhibit::NotConnected);
  std::vector<DisplayCell> cells(session.screen().size());
  session.screen().render(cells);
  CHECK_EQ(cells[0].character, U'K');
  // Keys do nothing and give no data for the next connection.
  session.type(U'x');
  session.key(Key::Enter);
  negotiate(session);
  CHECK(session.info().owner == OperatorInfo::Owner::Application);
  CHECK_EQ(session.take_output(), Bytes{});
}

TEST(trace_shows_the_data) {
  Session3270 session({});
  session.connected(kStart);
  CHECK(session.trace().entries().empty());
  session.trace().enable(true);
  session.receive(bytes("IAC DO BINARY"), kStart);
  session.take_output();
  const auto& entries = session.trace().entries();
  CHECK_EQ(entries.size(), 2u);
  CHECK(entries[0].kind == TraceEntry::Kind::Received);
  CHECK_EQ(entries[1].data, bytes("IAC WILL BINARY"));
  const std::string text = Trace::format({{}, TraceEntry::Kind::Sent, bytes("\"AB\" 00"), {}}, CodePage::find(37));
  CHECK_EQ(text, "0.000 Sent 3 bytes\n  0000  c1 c2 00" + std::string(39, ' ') + "  AB.\n");
}

TEST(trace_has_a_limit) {
  Trace trace;
  trace.enable(true);
  const Bytes block(1024 * 1024);
  for (int i = 0; i < 20; ++i) {
    trace.add(TraceEntry::Kind::Received, block);
  }
  CHECK(trace.entries().size() <= 4);
  CHECK_EQ(trace.total(), 20u);
}

namespace {

/// Shows the protected functions of Telnet to a test.
class PlainTelnet : public Telnet {
 public:
  using Telnet::request_local;
  Bytes data;

 private:
  bool accept_local(std::uint8_t opt) const override { return opt == option::kNewEnviron; }
  bool accept_remote(std::uint8_t) const override { return false; }
  void on_data(ByteView received) override { append(data, received); }
  std::string next_terminal_type() override { return "T"; }
};

}  // namespace

TEST(telnet_environment) {
  PlainTelnet telnet;
  telnet.set_environment({{"USER", "ME", false}, {"X\x01", "\xff", true}});
  telnet.receive(bytes("IAC DO NEW-ENVIRON IAC SB NEW-ENVIRON 01 00 'USER' IAC SE"));
  CHECK_EQ(telnet.take_output(),
           bytes("IAC WILL NEW-ENVIRON IAC SB NEW-ENVIRON 00 00 'USER' 01 'ME' IAC SE"));
  // ESC comes before a code in a name, and X'FF' comes two times.
  telnet.receive(bytes("IAC SB NEW-ENVIRON 01 03 IAC SE"));
  CHECK_EQ(telnet.take_output(), bytes("IAC SB NEW-ENVIRON 00 03 'X' 02 01 01 IAC IAC IAC SE"));
}

TEST(telnet_request_has_no_loop) {
  PlainTelnet telnet;
  telnet.request_local(option::kBinary, true);
  telnet.request_local(option::kBinary, true);
  CHECK_EQ(telnet.take_output(), bytes("IAC WILL BINARY"));
  telnet.receive(bytes("IAC DO BINARY 'a' IAC IAC 'b'"));
  CHECK_EQ(telnet.take_output(), Bytes{});
  CHECK(telnet.local_enabled(option::kBinary));
  CHECK_EQ(telnet.data, bytes("'a' ff 'b'"));
}
