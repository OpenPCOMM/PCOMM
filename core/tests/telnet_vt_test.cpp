// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/telnet_vt.h"

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// A connection that keeps the bytes for the terminal.
struct TesterVt {
  Bytes text;
  TelnetVt telnet;

  explicit TesterVt(TelnetVt::Options options = {})
      : telnet(std::move(options), [this](ByteView data) { text.insert(text.end(), data.begin(), data.end()); }) {
    telnet.reset();
  }
  /// Give bytes from the host and return the answer.
  Bytes host(const std::string& data) {
    telnet.receive(bytes(data));
    return telnet.take_output();
  }
  /// Send bytes and return what goes to the host.
  Bytes send(const std::string& data) {
    telnet.send(bytes(data));
    return telnet.take_output();
  }
};

}  // namespace

TEST(telnet_vt_terminal_types) {
  TesterVt t({.terminal_types = {"VT340", "VT220"}, .size = {}});
  CHECK_EQ(t.host("FF FD 18"), bytes("FF FB 18"));
  const std::string ask = "FF FA 18 01 FF F0";
  for (const char* name : {"'VT340'", "'VT220'", "'VT220'", "'VT340'"}) {
    CHECK_EQ(t.host(ask), bytes(std::string("FF FA 18 00 ") + name + " FF F0"));
  }
}

TEST(telnet_vt_window_size) {
  // 255 columns: the byte X'FF' in the size is sent two times.
  TesterVt t({.terminal_types = {"VT220"}, .size = {36, 255}});
  CHECK_EQ(t.host("FF FD 1F"), bytes("FF FB 1F FF FA 1F 00 FF FF 00 24 FF F0"));
  t.telnet.resize({36, 255});
  CHECK_EQ(t.telnet.take_output(), Bytes{});
  t.telnet.resize({24, 300});
  CHECK_EQ(t.telnet.take_output(), bytes("FF FA 1F 01 2C 00 18 FF F0"));
}

TEST(telnet_vt_carriage_return) {
  TesterVt t;
  CHECK_EQ(t.send("0D"), bytes("0D 00"));
  CHECK_EQ(t.send("0D 0A 41"), bytes("0D 0A 41"));
  // The NUL can come in a different call. Other NUL bytes stay.
  t.host("41 0D");
  t.host("00 42 00");
  CHECK_EQ(t.text, bytes("41 0D 42 00"));
  // The binary mode changes nothing.
  CHECK_EQ(t.host("FF FD 00 FF FB 00"), bytes("FF FB 00 FF FD 00"));
  t.text.clear();
  t.host("0D 00");
  CHECK_EQ(t.text, bytes("0D 00"));
  CHECK_EQ(t.send("0D FF"), bytes("0D FF FF"));
}

TEST(telnet_vt_echo) {
  TesterVt t;
  CHECK(t.telnet.local_echo());
  CHECK_EQ(t.host("FF FB 01 FF FB 03"), bytes("FF FD 01 FF FD 03"));
  CHECK(!t.telnet.local_echo());
  // The program never echoes for the host, and it refuses unknown options.
  CHECK_EQ(t.host("FF FD 01 FF FD 23"), bytes("FF FC 01 FF FC 23"));
}
