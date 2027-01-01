// SPDX-License-Identifier: AGPL-3.0-only
// The expected bytes are from "DRDA, Version 4" of The Open Group: volume 3
// for the messages, and volume 1, chapter 5, for the data.
#include <algorithm>

#include "fake_server.h"
#include "openpcomm/ddm.h"
#include "openpcomm/drda_data.h"
#include "test.h"

using namespace openpcomm;
using test::ebcdic;
using test::hex;

namespace {

/// Return the environment of IBM i.
DrdaEnvironment host() {
  DrdaEnvironment out;
  CHECK(out.set_name("QTDSQL400"));
  out.single_ccsid = out.mixed_ccsid = 37;
  return out;
}

/// Read one row of data with a description.
SqlRow read_row(const std::string& description, const std::string& data, int binary = CcsidDecoder::kBinary) {
  DrdaRows rows;
  CHECK_EQ(rows.describe(hex(description), host(), binary), "");
  rows.add(hex(data));
  SqlRow out;
  SqlResult result;
  CHECK(rows.next(out, result));
  CHECK_EQ(result.code, 0);
  CHECK(!rows.next(out, result));
  return out;
}

}  // namespace

TEST(ddm_chain) {
  // A command, a command with an object, and a last command. The flags show
  // that a message follows, and that it has the same number.
  DdmWriter chain;
  chain.command(Ddm::Commit);
  chain.command(Ddm::ExecuteImmediate).number(Ddm::SecurityMechanism, 3, 2);
  chain.object(Ddm::SqlStatement).data(hex("00 00000001 C1 FF"));
  chain.command(Ddm::Rollback);
  CHECK_EQ(chain.take(), hex("000A D041 0001 0004 200E"
                             "0010 D051 0002 000A 200A 0006 11A2 0003"
                             "0011 D043 0002 000B 2414 00 00000001 C1 FF"
                             "000A D001 0003 0004 200F"));
  // The next chain starts again with number 1.
  chain.command(Ddm::Commit);
  CHECK_EQ(chain.take(), hex("000A D001 0001 0004 200E"));
}

TEST(ddm_text_and_group) {
  DdmWriter chain;
  chain.command(Ddm::AccessDatabase).text(Ddm::User, "USER1").begin(Ddm::TypeOverrides);
  chain.number(Ddm::SingleByteCcsid, 1208, 2).number(Ddm::MixedByteCcsid, 1208, 2).end();
  CHECK_EQ(chain.take(), hex("0023 D001 0001 001D 2001 0009 11A0 E4E2C5D9F1 0010 0035 0006 119C 04B8 0006 119E 04B8"));
}

TEST(ddm_segments) {
  // An object of 100,000 bytes has a longer length field, and it comes in
  // four segments. Each part of the data can come alone.
  Bytes data(100000);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 7);
  }
  DdmWriter chain;
  chain.command(Ddm::OpenQueryReply);
  chain.object(Ddm::QueryData).data(data);
  const Bytes sent = chain.take();
  CHECK_EQ(sent.size(), 10U + 100000 + 14 + 3 * 2);
  CHECK_EQ(Bytes(sent.begin() + 10, sent.begin() + 24), hex("FFFF D003 0001 8008 241B 000186A0"));
  CHECK_EQ(Bytes(sent.begin() + 10 + 32767, sent.begin() + 12 + 32767), hex("FFFF"));

  DdmReader reader;
  std::vector<DdmMessage> messages;
  for (std::size_t at = 0; at < sent.size(); at += 999) {
    reader.add(ByteView(sent).subspan(at, std::min<std::size_t>(999, sent.size() - at)));
    while (auto message = reader.next()) {
      messages.push_back(std::move(*message));
    }
  }
  CHECK_EQ(messages.size(), 2U);
  CHECK(messages[0].code == Ddm::OpenQueryReply && messages[0].more);
  CHECK(messages[1].code == Ddm::QueryData && !messages[1].more);
  CHECK(messages[1].data == data);
}

TEST(ddm_data_that_is_not_ddm) {
  const std::string text = "HTTP/1.1 400 Bad Request";
  DdmReader reader;
  reader.add(Bytes(text.begin(), text.end()));
  CHECK(!reader.next());
  CHECK(reader.failed());
}

TEST(drda_numbers) {
  // INTEGER, SMALLINT, BIGINT, DECIMAL(5,2), DECIMAL(4,0), NUMERIC(5,3),
  // DOUBLE and REAL. Each one can be NULL.
  const std::string description = "1B76D0 030004 050002 170008 0F0502 0F0400 110503 0B0008 0D0004 0971E0540001D00001 0671F0E00000";
  const SqlRow row = read_row(description,
                              "FF00 00FFFFFFFE 007FFF 00FFFFFFFFFFFFFFFF 0012345D 0001234F 00F0F0F1F2D3"
                              "00BFF8000000000000 003DCCCCCD");
  const char* expected[] = {"-2", "32767", "-1", "-123.45", "1234", "-0.123", "-1.5", "0.1"};
  CHECK_EQ(row.size(), std::size(expected));
  for (std::size_t i = 0; i < row.size(); ++i) {
    CHECK_EQ(row[i].value_or("NULL"), expected[i]);
  }
  for (const auto& value : read_row(description, "FF00 FFFFFFFFFFFFFFFF")) {
    CHECK(!value);
  }
  // Zero does not have a sign, and it has one digit before the point.
  CHECK_EQ(read_row("0676D0 0E0502 0671E4D00001", "FF00 00000D").at(0).value_or(""), "0.00");
  CHECK_EQ(read_row("0676D0 0E0505 0671E4D00001", "FF00 01000C").at(0).value_or(""), "0.01000");
}

TEST(drda_text) {
  // CHAR(5), VARCHAR(10), VARGRAPHIC(4) with Unicode, DATE, TIME and
  // TIMESTAMP.
  const SqlRow row = read_row("1576D0 300005 33000A 390004 20000A 220008 25001A 0971E0540001D00001",
                              "FF00 C1C2404040 00 0003 81824A 00 0002 00C4 20AC"
                              "F2F0F2F460F0F260F2F9 F1F24BF3F44BF5F6"
                              "00 F2F0F2F460F0F260F2F960F1F24BF3F44BF5F64BF7F8F9F0F0F0");
  CHECK_EQ(row.at(0).value_or(""), "AB");
  CHECK_EQ(row.at(1).value_or(""), "ab\xc2\xa2");
  CHECK_EQ(row.at(2).value_or(""), "\xc3\x84\xe2\x82\xac");
  CHECK_EQ(row.at(3).value_or(""), "2024-02-29");
  CHECK_EQ(row.at(4).value_or(""), "12:34:56");
  CHECK_EQ(row.at(5).value_or(""), "2024-02-29 12:34:56.789000");
}

TEST(drda_ccsid_of_one_column) {
  // The standard, figure 5-99: a different identifier for text with its own
  // CCSID. Here X'99' is fixed text with CCSID 273.
  const std::string description = "07780005010130 0C709910 00000111 01007FFF 0976D0 300001 990001 0671E4D00001";
  const SqlRow row = read_row(description, "FF00 4A 4A");
  CHECK_EQ(row.at(0).value_or(""), "\xc2\xa2");
  CHECK_EQ(row.at(1).value_or(""), "\xc3\x84");
  DrdaRows rows;
  CHECK(rows.describe(hex("07780005010130 0C709910 000013A3 01007FFF 0676D0 990001"), host(), 37).find("CCSID 5027") !=
        std::string::npos);
  CHECK(rows.describe(hex("0676D0 C88004"), host(), 37).find("CAST") != std::string::npos);
}

TEST(drda_bytes) {
  // Columns with CCSID 65535 are bytes. The user can read them as text.
  CHECK_EQ(read_row("0676D0 290005", "FF00 00 0002 C1F0").at(0).value_or(""), "C1F0");
  CHECK_EQ(read_row("0676D0 260002", "FF00 C1F0", 37).at(0).value_or(""), "A0");
}

TEST(drda_row_in_two_blocks) {
  DrdaRows rows;
  CHECK_EQ(rows.describe(hex("0976D0 020004 32000A 0671E4D00001"), host(), 37), "");
  const Bytes data = hex("FF00 00000001 0003 C1C2C3 FF00 00000002 0001 C4");
  // The end of a block can be at each position.
  for (std::size_t cut = 0; cut <= data.size(); ++cut) {
    std::vector<SqlRow> found;
    SqlRow row;
    SqlResult result;
    for (const auto part : {ByteView(data).first(cut), ByteView(data).subspan(cut)}) {
      rows.add(part);
      while (rows.next(row, result)) {
        found.push_back(row);
      }
    }
    CHECK_EQ(found.size(), 2U);
    CHECK_EQ(found.back().at(1).value_or(""), "D");
  }
}

TEST(drda_sql_state) {
  // The standard, figures 5-33 and 5-34: the code, the state, the program,
  // six numbers, eleven flags, and the texts.
  Bytes data = hex("00 FFFFFF34");
  append(data, ebcdic("42704QSQXXXXX"));
  append(data, hex("00 00000000 00000000 00000007 00000000 00000000 00000000"));
  append(data, ebcdic("           "));
  append(data, hex("0000 0005 C1C2FFC3C4 0000 FF"));
  const DrdaEnvironment environment = host();
  DrdaCursor in(data, environment);
  const SqlResult result = read_sql_result(in);
  CHECK(!in.failed() && in.left() == 0);
  CHECK_EQ(result.code, -204);
  CHECK_EQ(result.state, "42704");
  CHECK_EQ(result.rows, 7);
  CHECK_EQ(result.tokens, "AB CD");
  CHECK(result.message().find("does not exist") != std::string::npos);
  // An absent group is a good result.
  const Bytes absent = hex("FF");
  DrdaCursor good(absent, environment);
  CHECK(!read_sql_result(good).failed());
}

TEST(drda_columns) {
  // The standard, figures 5-36 to 5-40.
  const std::string names = "00 0000 0004 D5C1D4C5 0000 0003 D3C1C2 0000 0000 0000 FF FF";
  const Bytes data = hex("FF 00 0000 0000 0000 0000 0000 0000 0000 0000 0000 0002"
                         "0000 0000 0000000000000014 01C1 0025" + names +
                         "0007 0002 0000000000000702 01E4 0000" + names);
  const DrdaEnvironment environment = host();
  DrdaCursor in(data, environment);
  std::vector<SqlColumn> columns;
  CHECK(!read_sql_columns(in, columns).failed());
  CHECK(!in.failed() && in.left() == 0);
  CHECK_EQ(columns.size(), 2U);
  CHECK(columns.at(0) == (SqlColumn{.name = "NAME", .label = "LAB", .kind = SqlKind::Text, .length = 20}));
  CHECK_EQ(sql_type(columns.at(1)), "DECIMAL(7, 2)");
  CHECK(!columns.at(1).nullable);
}

TEST(drda_parameters) {
  const std::vector<SqlColumn> columns = {{.name = "I", .kind = SqlKind::Integer, .length = 4},
                                          {.name = "D", .kind = SqlKind::Decimal, .precision = 6, .scale = 2},
                                          {.name = "F", .kind = SqlKind::Float, .length = 8},
                                          {.name = "T"},
                                          {.name = "B", .kind = SqlKind::Binary, .length = 2},
                                          {.name = "N"}};
  const DrdaParameters parameters(columns);
  CHECK_EQ(parameters.descriptor(), hex("1576D0 170008 0F0602 0B0008 3F7FFF 297FFF 3F7FFF 0671E4D00001"));
  Bytes data;
  CHECK_EQ(parameters.write({"-2", "-12.5", "1.5", "\xc3\x84", "C1F0", std::nullopt}, data), -1);
  CHECK_EQ(data, hex("00 00FFFFFFFFFFFFFFFE 000001250D 003FF8000000000000 000002C384 000002C1F0 FF"));
  // Each column finds its incorrect values.
  const SqlRow good = {"1", "1", "1", "1", "01", "1"};
  const char* bad[] = {"1x", "12345.6", "", nullptr, "1"};
  for (std::size_t i = 0; i < std::size(bad); ++i) {
    SqlRow row = good;
    if (bad[i] != nullptr) {
      row[i] = bad[i];
      CHECK_EQ(parameters.write(row, data), static_cast<int>(i));
    }
  }
  for (const char* value : {"", "-", ".", "1.234", "1-", "1,2"}) {
    SqlRow row = good;
    row[1] = value;
    CHECK_EQ(parameters.write(row, data), 1);
  }
}

TEST(drda_parameters_of_many_columns) {
  // One group has a maximum of 84 columns.
  const DrdaParameters parameters(std::vector<SqlColumn>(100));
  const Bytes& data = parameters.descriptor();
  CHECK_EQ(data.size(), 3U + 84 * 3 + 3 + 16 * 3 + 6);
  CHECK_EQ(Bytes(data.begin(), data.begin() + 3), hex("FF76D0"));
  CHECK_EQ(Bytes(data.begin() + 255, data.begin() + 258), hex("337F00"));
}
