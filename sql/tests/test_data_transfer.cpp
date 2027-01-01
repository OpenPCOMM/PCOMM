// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/data_transfer.h"

#include "fake_server.h"
#include "memory_file.h"
#include "test.h"

using namespace openpcomm;
using test::hex;

namespace {

/// The server, the file and the result of a transfer.
struct Scene {
  std::shared_ptr<test::ServerState> server = std::make_shared<test::ServerState>();
  DataRequest request;
  std::string file;
  std::string error;
  bool good_file = false;
  std::size_t rows = 0;

  Scene() {
    request.table = "MYLIB/STOCK";
    // The columns ID INTEGER NOT NULL and NAME VARCHAR(10).
    server->columns = hex("FF FF 0002"
                          "0000 0000 0000000000000004 01F0 0000 00 0000 0000 0002 C9C4 0000 0000 0000 0000 FF FF"
                          "0000 0000 000000000000000A 01C1 0025 00 0000 0000 0004 D5C1D4C5 0000 0000 0000 0000 FF FF");
    server->description = hex("0976D0 020004 33000A 0671E4D00001");
    server->blocks = {hex("FF00 00000001 00 0003 C1C2C3 FF00 0000"), hex("0002 FF")};
  }

  /// Do a transfer until its end.
  void transfer(bool send) {
    /// A file that gives its text to the scene.
    class File final : public TransferFile {
     public:
      explicit File(Scene& scene) : scene_(scene), data_(scene.file) {}
      std::optional<Bytes> read(std::size_t size) override { return data_.read(size); }
      bool write(ByteView data) override { return data_.write(data); }
      bool close(bool good) override {
        scene_.good_file = good;
        scene_.file = data_.text();
        return true;
      }

     private:
      Scene& scene_;
      test::MemoryFile data_;
    };
    auto database = std::make_unique<Database>(std::make_unique<test::FakeServer>(server),
                                               DatabaseLogin{.database = "MYSYS", .user = "USER1", .password = "SECRET"});
    const auto work = DataTransfer::make(send, request, std::move(database),
                                         [this](std::string&) { return std::make_unique<File>(*this); });
    work->start();
    for (int i = 0; i < 100000 && !work->finished(); ++i) {
      work->run(Database::Clock::now());
    }
    CHECK(work->finished());
    error = work->error();
    rows = work->rows();
  }
};

}  // namespace

TEST(data_start_of_the_connection) {
  Scene scene;
  scene.transfer(false);
  // EXCSAT and ACCSEC. The name of the database has 18 characters.
  CHECK_EQ(scene.server->first,
           hex("0055 D041 0001 004F 1041"
               "000D 115E D6978595D7C3D6D4D4"
               "000D 116D D6978595D7C3D6D4D4"
               "000C 115A D6D7C3F0F1F0F0F0"
               "0018 1404 1403 0007 2407 0007 1474 0005 240F 0007 1440 0007"
               "000D 1147 D6978595D7C3D6D4D4"
               "0026 D001 0002 0020 106D 0006 11A2 0003 0016 2110 D4E8E2E8E2 40404040404040404040404040"));
}

TEST(data_receive) {
  for (const std::size_t part : {1U, 100000U}) {
    Scene scene;
    scene.server->part = part;
    scene.transfer(false);
    CHECK_EQ(scene.error, "");
    CHECK(scene.good_file);
    CHECK_EQ(scene.rows, 2U);
    CHECK_EQ(scene.file, "\xef\xbb\xbfID,NAME\r\n1,ABC\r\n2,\r\n");
    CHECK(scene.server->statements == std::vector<std::string>{"SELECT * FROM MYLIB.STOCK"});
  }
}

TEST(data_receive_makes_the_package) {
  Scene scene;
  scene.server->has_package = false;
  scene.transfer(false);
  CHECK_EQ(scene.error, "");
  CHECK_EQ(scene.rows, 2U);
  const std::vector<Ddm> bind = {Ddm::PrepareStatement, Ddm::OpenQuery, Ddm::BeginBind, Ddm::EndBind, Ddm::Commit,
                                 Ddm::PrepareStatement, Ddm::OpenQuery, Ddm::ContinueQuery};
  CHECK(std::vector<Ddm>(scene.server->commands.begin() + 4, scene.server->commands.end()) == bind);
  // The package has three names of 18 characters, a token and the section.
  Bytes name = test::ebcdic("MYSYS             QGPL              OPENPCOMM         OPCOMM01");
  name.insert(name.end(), {0, 1});
  CHECK_EQ(scene.server->sections.back(), name);
}

TEST(data_receive_member) {
  Scene scene;
  scene.request.table = "mylib/qclsrc(start)";
  scene.request.columns = "SRCDTA";
  scene.request.where = "SRCSEQ > 1";
  scene.request.order = "SRCSEQ";
  scene.request.most_rows = 5;
  scene.transfer(false);
  CHECK_EQ(scene.error, "");
  CHECK_EQ(scene.server->statements.at(0), "CREATE ALIAS QTEMP.OPENPCOMM FOR mylib.qclsrc(start)");
  CHECK_EQ(scene.server->statements.at(1),
           "SELECT SRCDTA FROM QTEMP.OPENPCOMM WHERE SRCSEQ > 1 ORDER BY SRCSEQ FETCH FIRST 5 ROWS ONLY");
}

TEST(data_receive_errors) {
  Scene password;
  password.server->security_code = 0x0f;
  password.transfer(false);
  CHECK_EQ(password.error, "The password is not correct.");

  Scene encrypted;
  encrypted.server->mechanisms = hex("0009");
  encrypted.transfer(false);
  CHECK(encrypted.error.find("TLS") != std::string::npos);

  Scene disk;
  disk.server->description = hex("0676D0 CA8004");
  disk.transfer(false);
  CHECK(disk.error.find("CAST") != std::string::npos);
  CHECK(!disk.good_file);
}

TEST(data_send) {
  Scene scene;
  // The names of the file select the columns.
  scene.file = "name,id\r\nABC,1\r\n,2\r\n";
  scene.request.action = TableAction::Replace;
  scene.transfer(true);
  CHECK_EQ(scene.error, "");
  CHECK_EQ(scene.rows, 2U);
  const std::vector<std::string> statements = {"SELECT * FROM MYLIB.STOCK", "DELETE FROM MYLIB.STOCK",
                                               "INSERT INTO MYLIB.STOCK (NAME, ID) VALUES (?, ?)"};
  CHECK(scene.server->statements == statements);
  CHECK_EQ(scene.server->rows.at(0), hex("00 00 0003 414243 00 0000000000000001"));
  CHECK_EQ(scene.server->rows.at(1), hex("00 FF 00 0000000000000002"));
  CHECK(scene.server->commands.back() == Ddm::Commit);
}

TEST(data_send_to_a_new_table) {
  Scene scene;
  scene.file = "ID,NAME\r\n1,ABC\r\n";
  scene.request.action = TableAction::Create;
  scene.transfer(true);
  CHECK_EQ(scene.error, "");
  CHECK_EQ(scene.server->statements.at(0), "CREATE TABLE MYLIB.STOCK (ID INTEGER, NAME VARCHAR(3))");
  CHECK_EQ(scene.server->rows.size(), 1U);
}

TEST(data_send_errors) {
  Scene value;
  value.file = "ID,NAME\r\n1,A\r\ntwo,B\r\n";
  value.transfer(true);
  CHECK_EQ(value.error, "Row 2 of the data: the value two is not correct for the column ID.");
  CHECK(value.server->rows.empty());

  Scene name;
  name.file = "ID,COLOR\r\n1,A\r\n";
  name.transfer(true);
  CHECK(name.error.find("the column COLOR") != std::string::npos);

  Scene key;
  key.file = "ID,NAME\r\n1,A\r\n2,B\r\n3,C\r\n";
  key.server->bad_row = 2;
  key.transfer(true);
  CHECK(key.error.starts_with("Row 2 of the data: The table already has a row with this key"));

  // The reply about the end of the work must not hide the cause.
  Scene canceled;
  canceled.file = key.file;
  canceled.server->bad_row = 2;
  canceled.server->cancels = true;
  canceled.transfer(true);
  CHECK(canceled.error.starts_with("Row 2 of the data: The table already has a row with this key"));
}

TEST(data_request_names) {
  CHECK(TableName::parse("LIB/FILE(MBR)") == (TableName{"LIB", "FILE", "MBR"}));
  CHECK(TableName::parse("LIB.FILE") == (TableName{"LIB", "FILE", ""}));
  CHECK(TableName::parse("FILE") == (TableName{"", "FILE", ""}));
  CHECK_EQ(TableName::parse(" \"a.b\"/\"c d\" ").sql(), "\"a.b\".\"c d\"");
  CHECK_EQ(TableName::parse("LIB/MY-FILE").sql(), "LIB.\"MY-FILE\"");
  CHECK_EQ(sql_name("say \"x\""), "\"say \"\"x\"\"\"");
  CHECK_EQ(sql_name("#CODE"), "#CODE");
}

TEST(data_request_file) {
  DataRequest request;
  request.host = "as400.example.com";
  request.secure = false;
  request.port = 4460;
  request.table = "LIB/FILE";
  request.where = "NAME = 'A;B'\r\nAND ID > 1";
  request.most_rows = 10;
  request.binary_ccsid = 65535;
  request.action = TableAction::Replace;
  request.format = {.format = TableFormat::Dif, .header = false, .code_page = 850, .separator = ';', .decimal = ','};
  IniFile ini;
  request.write(ini);
  DataRequest copy;
  copy.read(IniFile(ini.text()));
  request.where = "NAME = 'A;B'  AND ID > 1";
  CHECK(copy == request);
  CHECK(ini.text().find("assword") == std::string::npos);
}
