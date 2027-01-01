// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the parts of TN5250E that a display session does not show: the
// printer device, the device names and damaged records. The bytes are from
// RFC 4777, sections 9 to 11.
#include "openpcomm/tn5250e.h"

#include <algorithm>

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// Keeps everything that the protocol gives.
struct Recorder : Tn5250Receiver {
  std::vector<Record5250> records;
  std::vector<StartupResponse> responses;
  Bytes printed;
  int groups = 0;
  bool accept = true;

  void on_5250(const Record5250& record) override { records.push_back(record); }
  void on_text(ByteView) override {}
  void on_startup(const StartupResponse& response) override { responses.push_back(response); }
  bool on_print(ByteView data, bool last) override {
    append(printed, data);
    groups += last;
    return accept;
  }
};

/// A connection with a recorder.
struct Connection {
  Recorder recorder;
  Tn5250e telnet;
  explicit Connection(Tn5250e::Options options) : telnet(std::move(options), recorder) {}

  /// Receive data in the notation of the scripts and return the answer.
  Bytes host(const std::string& text) {
    telnet.receive(bytes(text));
    return telnet.take_output();
  }
  /// Change to records.
  void start() {
    host("IAC DO TERMINAL-TYPE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD IAC DO BINARY IAC WILL BINARY IAC DO NEW-ENVIRON");
  }
};

}  // namespace

TEST(double_byte_printer_device) {
  // RFC 4777, section 8: the type 5553, and the feature for the language.
  for (const auto& [code_page, feature] :
       {std::pair{930, "2424J0"}, {1399, "2424J0"}, {933, "2424K0"}, {1388, "2424S0"}, {937, "2424C0"}}) {
    Tn5250e::Options options;
    options.code_page = code_page;
    options.printer = PrinterDevice{};
    options.printer->transform = false;
    Connection c(options);
    c.start();
    CHECK_EQ(c.host("IAC SB TERMINAL-TYPE 01 IAC SE"), bytes("IAC SB TERMINAL-TYPE 00 'IBM-5553-B01' IAC SE"));
    CHECK_EQ(c.host("IAC SB NEW-ENVIRON 01 IAC SE"),
             bytes(std::string("IAC SB NEW-ENVIRON 00 03 'IBMTRANSFORM' 01 '0' 03 'IBMIGCFEAT' 01 '") + feature + "' 03 'IBMSENDCONFREC' 01 'YES' IAC SE"));
    // The host makes the data of Host Print Transform for a one-byte printer.
    options.printer->transform = true;
    Connection with_transform(options);
    with_transform.start();
    CHECK_EQ(with_transform.host("IAC SB TERMINAL-TYPE 01 IAC SE"), bytes("IAC SB TERMINAL-TYPE 00 'IBM-3812-1' IAC SE"));
  }
}

TEST(printer_device) {
  PrinterDevice printer;
  printer.message_queue = "QSYSOPR";
  printer.message_library = "*LIBL";
  printer.font = "11";
  printer.transform = true;
  printer.model = "*HPII";
  printer.form_feed = 'C';
  printer.paper_source1 = 0xff;
  printer.paper_source2 = 1;
  printer.envelope = 2;
  printer.ascii899 = false;
  printer.custom_object = "MYWSCST";
  printer.custom_library = "MYLIB";
  Tn5250e::Options options;
  options.device_names = {"PCPRINTER"};
  options.printer = printer;
  Connection c(options);
  c.start();
  CHECK_EQ(c.host("IAC SB TERMINAL-TYPE 01 IAC SE"), bytes("IAC SB TERMINAL-TYPE 00 'IBM-3812-1' IAC SE"));
  // The values 0 to 3 in a binary value need an escape character, and the
  // byte X'FF' is two times on the line.
  CHECK_EQ(c.host("IAC SB NEW-ENVIRON 01 IAC SE"),
           bytes("IAC SB NEW-ENVIRON 00 03 'DEVNAME' 01 'PCPRINTER' 03 'IBMMSGQNAME' 01 'QSYSOPR' 03 'IBMMSGQLIB' 01 '*LIBL' "
                 "03 'IBMTRANSFORM' 01 '1' 03 'IBMMFRTYPMDL' 01 '*HPII' 03 'IBMFONT' 01 '11' 03 'IBMFORMFEED' 01 'C' "
                 "03 'IBMPPRSRC1' 01 FF FF 03 'IBMPPRSRC2' 01 02 01 03 'IBMENVELOPE' 01 02 02 03 'IBMASCII899' 01 '0' "
                 "03 'IBMWSCSTNAME' 01 'MYWSCST' 03 'IBMWSCSTLIB' 01 'MYLIB' "
                 "03 'IBMSENDCONFREC' 01 'YES' IAC SE"));
  // The answer of the host, figure 2 of section 10.
  c.host("00 49 12 A0 90 00 05 60 06 00 20 C0 00 3D 00 00 F8 F9 F0 F2 E3 C1 D9 C7 C5 E3 40 40 D7 C3 D7 D9 C9 D5 E3 C5 D9 40 "
         "00 00 00 00 IAC EOR");
  CHECK_EQ(c.recorder.responses.size(), 1u);
  CHECK_EQ(c.recorder.responses[0].code, "8902");
  CHECK_EQ(c.recorder.responses[0].system, "TARGET");
  CHECK_EQ(c.recorder.responses[0].device, "PCPRINTER");
  CHECK(!c.recorder.responses[0].success());
  // A print record. The next one comes only after the answer.
  CHECK_EQ(c.host("00 1C 12 A0 01 01 06 18 00 01 00 00 \"PAGE\" IAC EOR"),
           bytes("00 0A 12 A0 01 02 04 00 00 01 IAC EOR"));
  CHECK_EQ(c.recorder.printed, bytes("\"PAGE\""));
  CHECK_EQ(c.recorder.groups, 0);
  // The record after the job has only the byte 0 (RFC 4777, figure 6).
  CHECK_EQ(c.host("00 11 12 A0 01 01 0A 08 00 01 00 00 00 00 00 00 00 IAC EOR"), bytes("00 0A 12 A0 01 02 04 00 00 01 IAC EOR"));
  CHECK_EQ(c.recorder.groups, 1);
  // The clear request ends the job. It has no data for the printer.
  CHECK_EQ(c.host("00 0A 12 A0 01 01 06 08 00 02 00 00 IAC EOR"), bytes("00 0A 12 A0 01 02 04 00 00 01 IAC EOR"));
  CHECK_EQ(c.recorder.printed.size(), 5u);
  CHECK_EQ(c.recorder.groups, 2);
  c.recorder.accept = false;
  CHECK_EQ(c.host("00 1C 12 A0 01 01 06 10 00 01 00 00 \"MORE\" IAC EOR"), Bytes{});
}

TEST(device_names_with_numbers) {
  Tn5250e::Options options;
  options.device_names = {"pc="};
  Connection c(options);
  c.start();
  std::string last;
  for (int i = 0; i < 40; ++i) {
    c.host("IAC SB NEW-ENVIRON 01 03 'DEVNAME' IAC SE");
    if (i == 0) {
      CHECK_EQ(c.telnet.device_name(), "PC1");
    } else if (i == 9) {
      CHECK_EQ(c.telnet.device_name(), "PCA");
    }
  }
  CHECK_EQ(c.telnet.device_name(), "PCZ");
}

TEST(damaged_5250_records) {
  Connection c({});
  c.start();
  for (const char* record : {"", "00", "00 0A 12 A0 00 00 04 00 00", "00 0A 12 A1 00 00 04 00 00 03",
                             "00 0A 12 A0 00 00 FE 00 00 03", "00 0A 12 A0 90 00 05 60 06 00", "00 0A 12 A0 01 01 20 00 00 01"}) {
    CHECK_EQ(c.host(std::string(record) + " IAC EOR"), Bytes{});
  }
  CHECK_EQ(c.recorder.records.size(), 0u);
  CHECK_EQ(c.recorder.responses.size(), 0u);
}

TEST(wrong_password_is_not_used_again) {
  Tn5250e::Options options;
  options.sign_on = SignOn{};
  options.sign_on->user = "QUSER";
  options.sign_on->password = "WRONG";
  Connection c(options);
  const std::string ask = "IAC SB NEW-ENVIRON 01 03 'IBMRSEED' 05 06 07 08 09 0A 0B 0C 03 'IBMSUBSPW' 00 03 IAC SE";
  const auto sends_password = [&] {
    c.telnet.reset();
    c.start();
    const Bytes reply = c.host(ask);
    return !std::ranges::search(reply, bytes("'IBMSUBSPW'")).empty();
  };
  CHECK(sends_password());
  c.host("00 49 12 A0 90 00 05 60 06 00 20 C0 00 3D 00 00 \"0004\" \"TARGET  \" \"          \" IAC EOR");
  CHECK(!sends_password());
  c.telnet.set_password("RIGHT");
  CHECK(sends_password());
}

// RFC 4777, section 6. Each connection needs a new ticket.
TEST(kerberos_ticket) {
  int tickets = 0;
  Tn5250e::Options options;
  options.sign_on = SignOn{};
  options.sign_on->method = SignOn::Method::Kerberos;
  options.sign_on->initial_menu = "main";
  options.sign_on->ticket = [&tickets] { return ++tickets < 3 ? std::string("\x60\x01\xff", 3) : std::string(); };
  Connection c(options);
  CHECK(c.telnet.uses_kerberos());
  const std::string ask = "IAC SB NEW-ENVIRON 01 03 'IBMTICKET' 03 'IBMIMENU' IAC SE";
  for (int i = 1; i <= 2; ++i) {
    c.telnet.reset();
    c.start();
    CHECK_EQ(c.host(ask), bytes("IAC SB NEW-ENVIRON 00 03 'IBMTICKET' 01 60 02 01 FF FF 03 'IBMIMENU' 01 'MAIN' IAC SE"));
    CHECK_EQ(tickets, i);
    // The trace must not show the ticket in the form on the line.
    CHECK((c.telnet.take_secrets() == std::vector<Bytes>{bytes("60 02 01 FF FF")}));
  }
  // Without a ticket, the host shows its sign-on screen.
  c.telnet.reset();
  c.start();
  CHECK_EQ(c.host(ask), bytes("IAC SB NEW-ENVIRON 00 IAC SE"));
}

TEST(startup_messages) {
  for (const char* code : {"I901", "I902", "I906"}) {
    CHECK((StartupResponse{code, "", ""}.success()));
  }
  CHECK((StartupResponse{"9999", "", ""}.message().find("9999") != std::string::npos));
  const StartupResponse disabled{"0004", "", ""};
  CHECK(disabled.message() != disabled.message(true));
}
