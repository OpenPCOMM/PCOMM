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

namespace {

/// Return the text of the last data that a session sent, as in a trace file.
std::string last_sent(Session& session) {
  session.take_output();
  return Trace::format(session.trace().entries().back(), CodePage::find(37));
}

}  // namespace

TEST(trace_hides_password_fields_3270) {
  Session3270 session({});
  negotiate(session);
  session.trace().enable(true);
  // An input field that shows, and one that does not show (attribute X'4C').
  session.receive(bytes("f5 c3 1d 40 13 11 40 c3 1d 60 1d 4c 11 40 c8 1d 60 IAC EOR"), kStart);
  session.type(U'u');
  session.receive(bytes("f1 c2 11 40 c5 13 IAC EOR"), kStart);
  session.type(U'x');
  session.key(Key::Enter);
  const std::string text = last_sent(session);
  CHECK(text.find("a4") != std::string::npos);
  CHECK(text.find("a7") == std::string::npos);
  CHECK(text.find("**") != std::string::npos);
  // The data on the line does not change.
  session.receive(bytes("f5 c3 1d 4c 13 11 40 c8 1d 60 IAC EOR"), kStart);
  session.type(U'x');
  session.key(Key::Enter);
  CHECK_EQ(session.take_output(), bytes("7d 40 c2 11 40 c1 a7 IAC EOR"));
}

TEST(trace_hides_secret_texts) {
  Trace trace;
  trace.enable(true);
  trace.hide(bytes("'AB'"));
  trace.hide(bytes("'BC'"));
  trace.add(TraceEntry::Kind::Received, bytes("'AB'"));
  trace.add(TraceEntry::Kind::Sent, bytes("'ABC-AB-A'"));
  trace.add(TraceEntry::Kind::Sent, bytes("'AB'"));
  const auto& entries = trace.entries();
  CHECK_EQ(entries[0].data, bytes("'AB'"));
  CHECK_EQ(entries[1].data, bytes("00 00 00 '-' 00 00 '-A'"));
  // A zero that is not a secret stays a zero.
  CHECK((entries[1].secret == std::vector<bool>{true, true, true, false, true, true, false, false}));
  CHECK_EQ(entries[2].data, bytes("'AB'"));
}

TEST(express_logon) {
  Session3270::Options options;
  options.express_application = "CICSA";
  Session3270 session(options);
  session.connected(kStart);
  CHECK_EQ((session.receive(bytes("IAC DO NEW-ENVIRON IAC SB NEW-ENVIRON 01 IAC SE"), kStart), session.take_output()),
           bytes("IAC WILL NEW-ENVIRON IAC SB NEW-ENVIRON 00 03 'IBMELF' 01 'YES' 03 'IBMAPPLID' 01 'CICSA' IAC SE"));
  // A change goes to the host without a request.
  session.set_express_application("TSO");
  CHECK_EQ(session.take_output(),
           bytes("IAC SB NEW-ENVIRON 02 03 'IBMELF' 01 'YES' 03 'IBMAPPLID' 01 'TSO' IAC SE"));
  session.set_express_application("TSO");
  CHECK_EQ(session.take_output(), Bytes{});
}

TEST(host_wants_tls) {
  Session3270 session({});
  session.connected(kStart);
  CHECK(!session.host_wants_tls());
  session.receive(bytes("IAC DO 2e"), kStart);
  CHECK_EQ(session.take_output(), bytes("IAC WONT 2e"));
  CHECK(session.host_wants_tls());
  session.disconnected();
  session.connected(kStart);
  CHECK(!session.host_wants_tls());
}

TEST(trace_keeps_known_secrets) {
  Trace trace;
  trace.add_sent(Bytes{1}, {true});
  trace.enable(true);
  trace.add_sent(Bytes{1, 2, 3}, {false, true, false});
  CHECK_EQ(trace.entries().size(), 1u);
  CHECK(trace.entries()[0].data == (Bytes{1, 0, 3}));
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

TEST(paste_types_lines_in_fields) {
  Session3270 session({});
  negotiate(session);
  // Two input fields, in rows 1 and 2, and a hidden one in row 3.
  session.receive(bytes("f5 c3 11 40 40 1d 40 13 11 c1 50 1d 40 11 c2 60 1d 4c c1 c2 11 c3 f0 1d 60 IAC EOR"), kStart);
  session.paste("ab\tc\x1b\r\nd\n");
  CHECK(session.info().inhibit == Inhibit::None);
  const std::string text = session.screen().text();
  CHECK_EQ(text, " ab c\r\n d\r\n");
  // The text stops at the protected field.
  session.point(3 * 80 + 1);
  session.paste("xy\nz");
  CHECK(session.info().inhibit == Inhibit::ProtectedField);
  CHECK_EQ(session.screen().text(), text);
}
