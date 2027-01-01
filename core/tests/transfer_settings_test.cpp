// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the settings of file transfers, for lists of files and for the
// queue.
#include "openpcomm/transfer_settings.h"

#include "host_script.h"
#include "openpcomm/transfer_queue.h"
#include "test.h"
#include "transfer_host.h"

using namespace openpcomm;
using Host = IndFileOptions::Host;
using test::bytes;

TEST(transfer_settings_in_profile) {
  TransferSettings settings;
  IniFile file;
  settings.write(file);
  CHECK_EQ(file.text(), "");  // The usual values are not in the file.
  settings.host = Host::Cms;
  settings.program = "XFER";
  settings.place = "B";
  settings.packet_size = 4096;
  settings.clear = TransferSettings::Clear::Never;
  settings.local_page = 1252;
  settings.changes = {{0x20ac, 0x9f}, {0xa3, 0x4a}};
  settings.types.push_back({"Listing",
                            {.format = IndFileOptions::RecordFormat::Fixed,
                             .record_length = 133,
                             .space = IndFileOptions::Space::Blocks,
                             .primary = 5,
                             .average_block = 400,
                             .other = "X;Y=1"}});
  settings.templates = {{"*.lst", "* LISTING A", "Listing"}};
  settings.write(file);
  CHECK(TransferSettings::read(file) == settings);
  CHECK_EQ(file.get("OpenPCOMM.Transfer", "Type4", ""),
           "Listing;format=F;record=133;primary=5;average=400;space=Blocks;other=X;Y=1");
  CHECK_EQ(file.get("OpenPCOMM.Transfer", "Translation", ""), "20AC:9F 00A3:4A");
  // Types that the user removed are also not in the file.
  settings.types.resize(1);
  settings.templates.clear();
  settings.write(file);
  CHECK(TransferSettings::read(file) == settings);
}

TEST(transfer_settings_with_errors) {
  CHECK(!parse_changes("20AC"));
  CHECK(!parse_changes("20AC:100"));
  CHECK(!parse_changes("G:10"));
  CHECK(!TransferType::parse(";text=Y"));
  CHECK(!TransferItem::parse("one|two"));
  IniFile file;
  file.set("OpenPCOMM.Transfer", "PacketSize", "1");
  file.set("OpenPCOMM.Transfer", "LocalCodePage", "12345");
  CHECK(TransferSettings::read(file) == TransferSettings{});
}

TEST(transfer_names) {
  TransferSettings settings;
  const auto send = [&](const std::string& name) { return settings.complete(true, name); };
  const auto receive = [&](const std::string& name) { return settings.complete(false, name); };
  CHECK_EQ(send("C:\\my files\\Annual-report 2026.txt").host, "ANNUALRE.TXT");
  CHECK_EQ(send("/home/x/7up.bin").host, "#7UP.BIN");
  CHECK_EQ(send("a.txt").type, "Text");
  CHECK_EQ(send("a.exe").type, "Binary");
  CHECK_EQ(receive("'USER.SRC.COBOL(PAYROLL)'").local, "payroll.cobol");
  CHECK_EQ(receive("'USER.SRC.COBOL(PAYROLL)'").type, "Text");
  CHECK_EQ(receive("MY.LOAD").local, "my.load");
  CHECK_EQ(receive("'A.B.C.DATA'").local, "c.data");
  CHECK_EQ(receive("ONE").local, "one");
  settings.place = "'USER.LIB'";
  CHECK_EQ(send("prog.cbl").host, "'USER.LIB(PROG)'");
  settings.place = "LIB";
  CHECK_EQ(send("prog.cbl").host, "LIB(PROG)");
  settings.host = Host::Cms;
  settings.place = "";
  CHECK_EQ(send("profile.exec").host, "PROFILE EXEC A");
  CHECK_EQ(receive("PROFILE EXEC A").local, "profile.exec");
  settings.host = Host::Cics;
  CHECK_EQ(send("queue1.txt").host, "QUEUE1");
}

TEST(transfer_templates) {
  TransferSettings settings;
  settings.templates = {{"*.cbl", "'USER.SRC(*)'", "Text"}, {"*.cbl", "never", "Binary"}, {"data*.*", "*.DATA", "Binary"}};
  CHECK(settings.complete(true, "D:\\src\\PAY.CBL") == (TransferItem{"D:\\src\\PAY.CBL", "'USER.SRC(PAY)'", "Text"}));
  CHECK(settings.complete(false, "'user.src(PAY)'") == (TransferItem{"pay.cbl", "'user.src(PAY)'", "Text"}));
  // The pattern for the host has fewer stars. The last ones have priority.
  CHECK_EQ(settings.complete(true, "data1.x").host, "X.DATA");
}

TEST(transfer_options) {
  TransferSettings settings;
  settings.timeout = 60;
  const auto options = settings.options(true, {"a", "B C", "Binary"}, 273);
  CHECK(options.has_value() && options->send && !options->clear && !options->file.text);
  CHECK_EQ(options->timeout.count(), 60);
  CHECK_EQ(options->text.host, CodePage::find(273));
  CHECK(!settings.options(true, {"a", "b", "Unknown"}, 37));
  settings.host = Host::Cms;
  CHECK(settings.options(false, {"a", "B C", "Text"}, 37)->clear);
}

TEST(transfer_list_file) {
  const TransferList list{{{"C:\\a.txt", "'A.B(C)'", "Text"}, {"b", "B B A", "Binary"}}};
  CHECK(TransferList::read(IniFile(list.to_file().text())).items == list.items);
  CHECK(TransferList::read(IniFile("x")).items.empty());
}

TEST(translation_changes) {
  TransferText::Options options;
  options.changes = {{0x20ac, 0x5b}};  // The Euro sign gets the code of the dollar sign.
  TransferText text(options);
  const std::string euro = "\xe2\x82\xac";
  const Bytes sent = text.to_host(Bytes(euro.begin(), euro.end()), true);
  CHECK_EQ(sent, Bytes{0x24});
  CHECK_EQ(text.to_local(sent), Bytes(euro.begin(), euro.end()));
}

// ---------------------------------------------------------------------------
// The queue

namespace {

/// A session with a host screen, and a queue with three files.
struct QueueTester {
  using State = TransferQueue::State;
  Session3270 session{[] {
    Session3270::Options options;
    options.tn3270e = false;
    return options;
  }()};
  test::MemoryFile::State files[3];
  TransferQueue queue{session,
                      {{"a", "A", "Text"}, {"b", "B", "Text"}, {"c", "C", "Text"}},
                      [this](const TransferItem& item, std::string& cause) { return make(item, cause); },
                      std::chrono::seconds(1)};
  TransferQueue::Clock::time_point now{std::chrono::hours(1)};

  QueueTester() {
    session.connected(now);
    receive("IAC DO 18 IAC SB 18 01 IAC SE IAC DO 19 IAC WILL 19 IAC DO 00 IAC WILL 00 f5 c3 IAC EOR");
  }
  std::unique_ptr<FileTransfer> make(const TransferItem& item, std::string& cause) {
    if (item.local == "b") {
      cause = "No file.";
      return nullptr;
    }
    IndFileTransfer::Options options;
    options.host_name = item.host;
    return std::make_unique<IndFileTransfer>(options, std::make_unique<test::MemoryFile>(files[item.local[0] - 'a']));
  }
  Bytes receive(const std::string& text) {
    session.receive(bytes(text), now);
    return session.take_output();
  }
  /// End a transfer as the host does.
  void finish() { receive("11 00 0c d0 00 12 'FT:MSG ' 00 11 d0 47 04 c0 80 61 00 0c 'TRANS03' IAC EOR"); }
};

}  // namespace

TEST(modem_settings_in_profile) {
  TransferSettings settings;
  settings.modem = {ModemProtocol::YmodemG, true, true, false};
  IniFile file;
  settings.write(file);
  CHECK_EQ(file.text(), "[OpenPCOMM.Transfer]\r\nProtocol=YMODEM-G\r\nStartHost=Y\r\nResume=Y\r\nAskForZmodem=N\r\n");
  CHECK(TransferSettings::read(file) == settings);
  IniFile usual;
  TransferSettings{}.write(usual);
  CHECK_EQ(usual.text(), "");
}

TEST(transfer_queue_does_all_files) {
  QueueTester t;
  CHECK(t.queue.tick(t.now));
  CHECK_EQ(t.session.take_output(), bytes("7d 40 d9 \"IND$FILE PUT A ASCII CRLF\" IAC EOR"));
  CHECK(!t.queue.tick(t.now));
  t.finish();
  t.now += std::chrono::seconds(2);
  CHECK(t.queue.tick(t.now));
  CHECK(t.queue.entries()[0].state == QueueTester::State::Complete);
  CHECK_EQ(t.queue.entries()[0].time.count(), 2000);
  CHECK_EQ(t.queue.entries()[0].message, "TRANS03");
  CHECK(!t.queue.tick(t.now));  // The pause.
  t.now += std::chrono::seconds(1);
  CHECK(t.queue.tick(t.now));
  CHECK_EQ(t.queue.entries()[1].message, "No file.");
  CHECK(t.queue.tick(t.now));  // The next file starts without a pause.
  CHECK(t.queue.entries()[2].state == QueueTester::State::Running);
  t.receive("f1 c3 IAC EOR");
  t.finish();
  CHECK(t.queue.tick(t.now));
  CHECK(t.queue.finished());
  CHECK_EQ(t.queue.count(QueueTester::State::Complete), 2u);
}

TEST(transfer_queue_stops) {
  QueueTester t;
  t.queue.tick(t.now);
  t.queue.stop();
  t.queue.stop();  // The host does not answer.
  CHECK(t.queue.tick(t.now));
  CHECK(t.queue.finished());
  CHECK_EQ(t.queue.entries()[2].message, "You stopped the transfer.");

  QueueTester lost;
  lost.queue.tick(lost.now);
  lost.session.disconnected();
  lost.queue.tick(lost.now);
  CHECK(lost.queue.finished());
  CHECK_EQ(lost.queue.entries()[0].message, "The connection ended.");
}
