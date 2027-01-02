// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the file transfer with IND$FILE.
#include <functional>

#include "host_script.h"
#include "openpcomm/session3270.h"
#include "test.h"
#include "transfer_host.h"

using namespace openpcomm;
using test::MemoryFile;
using State = FileTransfer::State;

namespace {

constexpr auto kGood = "TRANS03   File transfer complete$";

/// Return text as bytes.
Bytes ascii(const std::string& text) { return Bytes(text.begin(), text.end()); }

/// A terminal with one transfer, and a host.
struct Tester {
  MemoryFile::State file;
  Terminal3270 terminal{Terminal3270::Options{}};
  std::unique_ptr<IndFileTransfer> transfer;
  std::unique_ptr<test::TransferHost> host;

  /// @param screen   True for the method with the screen.
  /// @param options  The settings of the transfer.
  /// @param data     The data of the file.
  Tester(bool screen, const IndFileTransfer::Options& options, Bytes data = {}) {
    file.data = std::move(data);
    transfer = std::make_unique<IndFileTransfer>(options, std::make_unique<MemoryFile>(file));
    terminal.set_transfer(transfer.get());
    if (screen) {
      host = std::make_unique<test::ScreenHost>(terminal);
    } else {
      host = std::make_unique<test::FieldHost>(terminal);
    }
  }
};

/// Return binary data with each byte value, and with many equal bytes.
Bytes binary_data() {
  Bytes out(3000, 0);
  for (int i = 0; i < 20000; ++i) {
    out.push_back(static_cast<std::uint8_t>(i * 7 + i / 256));
  }
  return out;
}

/// Return the settings for a transfer without a change of the data.
IndFileTransfer::Options binary_options(bool send) {
  IndFileTransfer::Options options;
  options.send = send;
  options.file.text = options.file.lines = options.text.lines = false;
  return options;
}

}  // namespace

// ---------------------------------------------------------------------------
// The command

TEST(ind_file_commands) {
  using Options = IndFileOptions;
  CHECK_EQ(Options{}.command("IND$FILE", true, "MY.DATA"), "IND$FILE PUT MY.DATA ASCII CRLF");
  CHECK_EQ(Options{}.command("IND$FILE", false, "'A.B(C)'"), "IND$FILE GET 'A.B(C)' ASCII CRLF");
  Options tso{.format = Options::RecordFormat::Fixed,
              .record_length = 80,
              .block_size = 3120,
              .space = Options::Space::Tracks,
              .primary = 5,
              .secondary = 2};
  CHECK_EQ(tso.command("IND$FILE", true, "X"),
           "IND$FILE PUT X ASCII CRLF RECFM(F) LRECL(80) BLKSIZE(3120) SPACE(5,2) TRACKS");
  tso.space = Options::Space::Blocks;
  tso.average_block = 400;
  tso.secondary = 0;
  tso.format = Options::RecordFormat::Undefined;
  CHECK_EQ(tso.command("XFER", true, "X"), "XFER PUT X ASCII CRLF RECFM(U) LRECL(80) BLKSIZE(3120) SPACE(5) AVBLOCK(400)");
  // The file has its format already.
  CHECK_EQ(tso.command("IND$FILE", false, "X"), "IND$FILE GET X ASCII CRLF");
  tso.append = true;
  CHECK_EQ(tso.command("IND$FILE", true, "X"), "IND$FILE PUT X ASCII CRLF APPEND");
  Options cms{.host = Options::Host::Cms, .format = Options::RecordFormat::Variable, .record_length = 132};
  CHECK_EQ(cms.command("IND$FILE", true, "A B C"), "IND$FILE PUT A B C (ASCII CRLF RECFM V LRECL 132");
  cms = {.host = Options::Host::Cms, .text = false, .lines = false};
  CHECK_EQ(cms.command("IND$FILE", false, "A B C"), "IND$FILE GET A B C");
  Options cics{.host = Options::Host::Cics, .text = false, .lines = false};
  CHECK_EQ(cics.command("IND$FILE", true, "X"), "IND$FILE PUT X (BINARY NOCRLF");
  cics.other = "NOTRUNC";
  CHECK_EQ(cics.command("IND$FILE", true, "X"), "IND$FILE PUT X (BINARY NOCRLF NOTRUNC");
}

// ---------------------------------------------------------------------------
// The data

TEST(binary_files_stay_equal) {
  for (const bool screen : {false, true}) {
    const Bytes data = binary_data();
    Tester send(screen, binary_options(true), data);
    CHECK_EQ(send.host->get(), data);
    CHECK(send.transfer->state() == State::Running);
    send.host->finish(kGood);
    CHECK(send.transfer->state() == State::Complete);
    CHECK_EQ(send.transfer->bytes(), data.size());
    CHECK(send.file.closed && send.file.good);

    Tester receive(screen, binary_options(false));
    receive.host->put(data);
    receive.host->finish(kGood);
    CHECK(receive.transfer->state() == State::Complete);
    CHECK_EQ(receive.transfer->message(), "TRANS03   File transfer complete");
    CHECK_EQ(receive.file.data, data);
  }
}

TEST(text_files_stay_equal) {
  const Bytes text = ascii("First line [1]\r\nGr\xc3\xbc\xc3\x9f" "e \xe2\x82\xac 5\r\n\r\nLast\r\n");
  for (const int host_page : {37, 273, 1140, 1047}) {
    for (const bool screen : {false, true}) {
      IndFileTransfer::Options options;
      options.text.host = CodePage::find(host_page);
      Tester send(screen, options, text);
      Bytes line = send.host->get();
      line.push_back(0x1a);  // The host program adds this end sign.
      options.send = false;
      Tester receive(screen, options);
      receive.host->put(line);
      receive.host->finish(kGood);
      Bytes expected = text;
      if (host_page != 1140) {
        // These code pages do not have the Euro sign.
        const auto at = std::ranges::search(expected, Bytes{0xe2, 0x82, 0xac}).begin();
        expected.insert(expected.erase(at, at + 3), '?');
      }
      CHECK_EQ(receive.file.data, expected);
    }
  }
}

TEST(text_code_pages) {
  // IND$FILE makes X'5B' ("$" in code page 37) from "$". Code page 285 has
  // the pound sign there and the dollar sign at X'4A', for which the
  // program needs "[".
  TransferText::Options options;
  options.host = CodePage::find(285);
  TransferText uk(options);
  CHECK_EQ(uk.to_host(ascii("$\xc2\xa3"), true), ascii("[$"));
  CHECK_EQ(uk.to_local(ascii("[$")), ascii("$\xc2\xa3"));

  // Code page 850 has u umlaut at X'81'.
  options = {};
  options.local = PcCodePage::find(850);
  TransferText german(options);
  const Bytes line = german.to_host(Bytes{0x81}, true);
  CHECK_EQ(line.size(), 1u);
  CHECK_EQ(german.to_local(line), Bytes{0x81});
  CHECK(PcCodePage::find(12345) == nullptr);
  CHECK_EQ(PcCodePage::numbers().front(), PcCodePage::kUtf8);
}

TEST(text_in_parts) {
  // The parts divide a character and an end of a line. The start has the
  // sign of a UTF-8 file.
  TransferText text({});
  Bytes out;
  for (const std::uint8_t byte : ascii("\xef\xbb\xbf" "a\nb\r\n\xc3\xa9")) {
    append(out, text.to_host(Bytes{byte}, false));
  }
  const Bytes all = TransferText({}).to_host(ascii("a\r\nb\r\n\xc3\xa9"), true);
  CHECK_EQ(out, all);
  CHECK_EQ(Bytes(out.begin(), out.begin() + 6), ascii("a\r\nb\r\n"));
  // A character that is not complete at the end.
  CHECK_EQ(TransferText({}).to_host(Bytes{0xc3}, true).size(), 1u);
}

TEST(two_byte_text) {
  // The host makes X'0E' X'4481' X'4482' X'0F' from the text, thus the
  // program sends the ASCII that gives these bytes.
  TransferText::Options options;
  options.host = CodePage::find(939);
  const std::string local = "a\xe3\x81\x82\xe3\x81\x83" "b\r\n\xe3\x81\x82";
  TransferText text(options);
  Bytes sent;
  const Bytes bytes = ascii(local);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    append(sent, text.to_host(Bytes{bytes[i]}, i + 1 == bytes.size()));
  }
  CHECK_EQ(sent.size(), 14u);
  CHECK_EQ(int(sent[1]), 0x0e);
  CHECK_EQ(int(sent[2]), int(sent[4]));
  CHECK_EQ(int(sent[6]), 0x0f);
  CHECK_EQ(int(sent[13]), 0x0f);
  Bytes back;
  for (const std::uint8_t byte : sent) {
    append(back, text.to_local(Bytes{byte}));
  }
  CHECK_EQ(back, bytes);
  // A short record ends in a pair, without the Shift In.
  CHECK_EQ(text.to_local(Bytes(sent.begin() + 1, sent.begin() + 3)), Bytes{});
  CHECK_EQ(text.to_local(ascii("\r\nb")), ascii("\r\nb"));
}

TEST(text_with_line_feeds) {
  // Each part has one byte, so the parts divide each CR LF.
  TransferText::Options options;
  options.local_line_feed = true;
  TransferText text(options);
  Bytes out;
  for (const std::uint8_t byte : ascii("a\r\n\r\nb\rc\r\r\n\x1a")) {
    append(out, text.to_local(Bytes{byte}));
  }
  CHECK_EQ(out, ascii("a\n\nb\rc\r\n"));
}

TEST(controls_in_text) {
  TransferText::Options options;
  options.lines = false;
  TransferText text(options);
  Bytes controls;
  for (int i = 0; i < 0x20; ++i) {
    controls.push_back(static_cast<std::uint8_t>(i));
  }
  CHECK_EQ(text.to_host(controls, true), controls);
  CHECK_EQ(text.to_local(controls), controls);
}

// ---------------------------------------------------------------------------
// Errors

TEST(host_error_ends_transfer) {
  for (const bool screen : {false, true}) {
    Tester t(screen, binary_options(true), Bytes(100, 1));
    t.host->finish("TRANS17   Missing or incorrect TSO data set name$");
    CHECK(t.transfer->state() == State::Failed);
    CHECK_EQ(t.transfer->message(), "TRANS17   Missing or incorrect TSO data set name");
    CHECK(t.file.closed && !t.file.good);
  }
}

TEST(transfer_stops) {
  // With structured fields, the next request gets an error.
  Tester fields(false, binary_options(true), Bytes(100, 1));
  CHECK(fields.terminal.receive(test::bytes("11 00 05 d0 00 12")) == CommandResult::Done);
  fields.terminal.take_output();
  fields.transfer->stop();
  CHECK(fields.transfer->state() == State::Stopping);
  fields.terminal.receive(test::bytes("11 00 09 d0 46 11 01 04 00 80"));
  CHECK_EQ(*fields.terminal.take_output(), test::bytes("88 00 09 d0 46 08 69 04 01 00"));
  fields.host->finish("TRANS14   Stopped$");
  CHECK(fields.transfer->state() == State::Failed);
  CHECK_EQ(fields.transfer->message(), "You stopped the transfer.");

  // On the screen, the answer is PF2 with the status for a file error.
  Tester screen(true, binary_options(true), Bytes(100, 1));
  auto& host = static_cast<test::ScreenHost&>(*screen.host);
  host.control(0x8181);
  screen.transfer->stop();
  screen.terminal.receive(test::bytes("f5 c3 c2 1d c1 c1 81 11 5d 7f 1d f0"));
  CHECK_EQ(*screen.terminal.take_output(), test::bytes("f2 40 40 11 40 c2 c1 81 c3 81 81 94"));
  // The second call does not wait for the host.
  screen.transfer->stop();
  CHECK(screen.transfer->state() == State::Failed);
}

TEST(transfer_keeps_closed_file) {
  // The host sends data after the end. The file must not change.
  for (const bool screen : {false, true}) {
    Tester t(screen, binary_options(false));
    t.host->finish(kGood);
    CHECK(t.transfer->state() == State::Complete);
    if (screen) {
      t.terminal.receive(test::bytes("f5 c3 c1 81 81 81 82 5e c1 11 5d 7a 1d c1 11 5d 7f 1d f0"));
    } else {
      t.terminal.receive(test::bytes("11 00 05 d0 00 12 00 0d d0 47 04 c0 80 61 00 08 01 02 03"));
    }
    CHECK(t.file.data.empty());
    CHECK_EQ(t.transfer->bytes(), 0u);
  }
}

TEST(local_error_stops_transfer) {
  Tester t(false, binary_options(true));
  t.file.broken = true;
  t.terminal.receive(test::bytes("11 00 09 d0 46 11 01 04 00 80"));
  CHECK_EQ(*t.terminal.take_output(), test::bytes("88 00 09 d0 46 08 69 04 01 00"));
  t.host->finish("TRANS14   Stopped$");
  CHECK_EQ(t.transfer->message(), "The program cannot read the file.");
}

TEST(transfer_times_out) {
  Tester t(false, binary_options(true));
  const auto start = FileTransfer::Clock::time_point{} + std::chrono::hours(1);
  t.transfer->tick(start);
  t.transfer->tick(start + std::chrono::seconds(29));
  CHECK(!t.transfer->finished());
  t.transfer->tick(start + std::chrono::seconds(30));
  CHECK(t.transfer->state() == State::Failed);
  CHECK_EQ(t.transfer->message(), "The host did not start the transfer.");
}

TEST(read_modified_repeats_transfer_reply) {
  Tester t(false, binary_options(true), Bytes{1, 2, 3});
  t.terminal.receive(test::bytes("11 00 05 d0 00 12"));
  t.terminal.take_output();
  t.terminal.receive(test::bytes("11 00 09 d0 46 11 01 04 00 80"));
  const Bytes reply = *t.terminal.take_output();
  CHECK_EQ(reply, test::bytes("88 00 13 d0 46 05 63 06 00 00 00 01 c0 80 61 00 08 01 02 03"));
  t.terminal.receive(test::bytes("f6"));
  CHECK_EQ(*t.terminal.take_output(), reply);
}

TEST(transfer_data_without_transfer) {
  Terminal3270 terminal{Terminal3270::Options{}};
  terminal.receive(test::bytes("11 00 05 d0 00 12"));
  CHECK_EQ(*terminal.take_output(), test::bytes("88 00 09 d0 00 08 69 04 01 00"));
  terminal.receive(test::bytes("11 00 05 d0 41 12"));
  CHECK_EQ(*terminal.take_output(), test::bytes("88 00 05 d0 41 09"));
}

// ---------------------------------------------------------------------------
// The session

namespace {

/// A session with an old TN3270 connection.
struct SessionTester {
  MemoryFile::State file;
  Session3270 session;
  Session::Clock::time_point now{};

  static Session3270::Options options() {
    Session3270::Options out;
    out.tn3270e = false;
    return out;
  }
  SessionTester() : session(options()) {
    session.connected(now);
    receive("IAC DO 18 IAC SB 18 01 IAC SE IAC DO 19 IAC WILL 19 IAC DO 00 IAC WILL 00");
  }
  /// Give bytes to the session and return its output.
  Bytes receive(const std::string& text) {
    session.receive(test::bytes(text), now);
    return session.take_output();
  }
  /// Start to send a file.
  bool start(bool clear = false) {
    IndFileTransfer::Options transfer = binary_options(true);
    transfer.host_name = "A";
    transfer.clear = clear;
    return session.start_transfer(std::make_unique<IndFileTransfer>(transfer, std::make_unique<MemoryFile>(file)));
  }
};

}  // namespace

TEST(session_types_transfer_command) {
  SessionTester t;
  t.receive("f5 c3 11 40 40 1d 40 13 IAC EOR");
  CHECK(t.start());
  CHECK_EQ(t.session.take_output(), test::bytes("7d 40 4f 11 40 c1 \"IND$FILE PUT A\" IAC EOR"));
  // The input of the user has no function now.
  t.session.key(Key::Clear);
  t.session.type('x');
  CHECK_EQ(t.session.paste("text"), 0u);
  CHECK(t.session.take_output().empty());
  CHECK(!t.start());
  CHECK(t.session.take_transfer() == nullptr);
  t.session.disconnected();
  CHECK_EQ(t.session.take_transfer()->message(), "The connection ended.");
  CHECK(t.session.transfer() == nullptr);
}

TEST(session_clears_before_transfer) {
  SessionTester t;
  t.receive("f5 c3 'x' IAC EOR");
  CHECK(t.start(true));
  CHECK_EQ(t.session.take_output(), test::bytes("6d IAC EOR"));
  CHECK_EQ(t.receive("f1 c3 IAC EOR"), test::bytes("7d 40 4e \"IND$FILE PUT A\" IAC EOR"));
}

TEST(session_cannot_type_transfer_command) {
  SessionTester t;
  t.receive("f5 c3 11 40 40 1d f0 IAC EOR");
  CHECK(t.start());
  CHECK(t.session.transfer()->state() == State::Failed);
  t.session.key(Key::Reset);
  CHECK(t.session.info().inhibit == Inhibit::None);
}

TEST(session_without_screen_has_no_transfer) {
  MemoryFile::State file;
  Session3270 session(SessionTester::options());
  const auto start = [&] {
    return session.start_transfer(std::make_unique<IndFileTransfer>(binary_options(true), std::make_unique<MemoryFile>(file)));
  };
  CHECK(!start());
  session.connected({});
  session.receive(test::bytes("'login:'"), {});
  CHECK(!start());
  CHECK(session.transfer() == nullptr);
}

// ---------------------------------------------------------------------------
// The start of a ZMODEM transfer

TEST(zmodem_detector) {
  using Request = ZmodemDetector::Request;
  const auto examine = [](ZmodemDetector& detector, const std::string& text) {
    Bytes data = ascii(text);
    detector.examine(data);
    return std::string(data.begin(), data.end());
  };
  // The CAN is in a string of its own, because B is a hexadecimal digit.
  const std::string start = std::string("**\x18") + "B0";
  ZmodemDetector one;
  CHECK_EQ(examine(one, "rz\r*" + start + "0000"), "rz\r*");
  CHECK(one.request() == Request::HostSends);
  one.add(ascii("abc"));
  CHECK_EQ(one.take(), ascii(start + "0000abc"));
  CHECK(one.request() == Request::None);
  ZmodemDetector parts;
  for (const char c : start) {
    examine(parts, std::string(1, c));
    CHECK(parts.request() == Request::None);
  }
  CHECK_EQ(examine(parts, "1x"), "");
  CHECK(parts.request() == Request::HostReceives);
  CHECK_EQ(parts.take(), ascii(start + "1x"));
  ZmodemDetector none;
  CHECK_EQ(examine(none, start + "2 " + start.substr(0, 4) + "x"), start + "2 " + start.substr(0, 4) + "x");
  CHECK(none.request() == Request::None);
}
