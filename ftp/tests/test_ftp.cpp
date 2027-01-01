// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the FTP client with a host in the same program.
#include <deque>
#include <map>
#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "memory_file.h"
#include "openpcomm/ftp_client.h"
#include "test.h"

using namespace openpcomm;
using test::MemoryFile;
using State = FtpClient::State;

namespace {

/// What the host in this program has and does.
struct FakeHost {
  /// The answers for the commands that are not the usual ones. The key is
  /// the start of the command.
  std::map<std::string, std::string> answers;
  std::map<std::string, std::string> files;
  std::string list;
  std::vector<std::string> commands;
  std::vector<int> ports;  ///< The ports of the data connections.
  std::string close_after;  ///< The command after which the host closes the connection.

  // The data connection.
  std::string to_client;
  std::string from_client;
  bool connected = false;
  bool client_finished = false;
  bool close_data = false;
};

/// The data connection of the host.
class DataLink final : public Link {
 public:
  explicit DataLink(std::shared_ptr<FakeHost> host) : host_(std::move(host)) {}
  void open() override {
    host_->connected = true;
    host_->client_finished = false;
    set_state(LinkState::Open);
  }
  void close() override {
    host_->connected = false;
    set_state(LinkState::Closed);
  }
  void finish() override { host_->client_finished = true; }
  bool ended() const override { return ended_; }
  std::vector<std::uint8_t> poll() override {
    // The data arrives in small parts.
    const std::string part = host_->to_client.substr(0, 1000);
    host_->to_client.erase(0, part.size());
    if (part.empty() && std::exchange(host_->close_data, false)) {
      ended_ = true;
      set_state(LinkState::Failed, "The host closed the connection.");
    }
    return {part.begin(), part.end()};
  }
  void send(std::span<const std::uint8_t> data) override { host_->from_client.append(data.begin(), data.end()); }

 private:
  std::shared_ptr<FakeHost> host_;
  bool ended_ = false;
};

/// The control connection of the host.
class ControlLink final : public Link {
 public:
  explicit ControlLink(std::shared_ptr<FakeHost> host) : host_(std::move(host)) {}
  void open() override {
    set_state(LinkState::Open);
    answer("220-Welcome\r\n This is a test\r\n220 Ready");
  }
  void close() override { set_state(LinkState::Closed); }
  std::vector<std::uint8_t> poll() override {
    if (out_.empty() && host_->client_finished) {
      host_->client_finished = false;
      host_->files[name_] = std::exchange(host_->from_client, {});
      answer("226 Stored");
      host_->close_data = true;
    }
    // One byte each time.
    if (out_.empty()) {
      if (closes_) {
        set_state(LinkState::Failed, "The host closed the connection.");
      }
      return {};
    }
    const auto byte = static_cast<std::uint8_t>(out_[0]);
    out_.erase(0, 1);
    return {byte};
  }
  void send(std::span<const std::uint8_t> data) override {
    in_.append(data.begin(), data.end());
    for (auto end = in_.find("\r\n"); end != std::string::npos; end = in_.find("\r\n")) {
      const std::string line = in_.substr(0, end);
      in_.erase(0, end + 2);
      host_->commands.push_back(line);
      use(line);
      closes_ = line == host_->close_after;
    }
  }

 private:
  void answer(const std::string& text) { out_ += text + "\r\n"; }

  void use(const std::string& line) {
    for (const auto& [start, text] : host_->answers) {
      if (line.starts_with(start)) {
        answer(text);
        return;
      }
    }
    const std::string command = line.substr(0, line.find(' '));
    name_ = line.substr(std::min(command.size() + 1, line.size()));
    if (command == "USER") {
      answer("331 Password");
    } else if (command == "PASS") {
      answer("230 Hello");
    } else if (command == "PWD") {
      answer("257 \"/home/a \"\"b\"\"\" is the folder");
    } else if (command == "EPSV") {
      answer("229 Entering Extended Passive Mode (|||6446|)");
    } else if (command == "LIST" || command == "MLSD" || command == "RETR") {
      const bool file = command == "RETR";
      if (file && !host_->files.contains(name_)) {
        answer("550 No such file");
        return;
      }
      host_->to_client = file ? host_->files[name_] : host_->list;
      host_->close_data = true;
      answer("150 Data follows\r\n226 Complete");
    } else if (command == "STOR" || command == "APPE") {
      answer("150 Send");
    } else if (command == "FEAT") {
      answer("500 Unknown");
    } else if (command == "RNFR") {
      answer("350 New name");
    } else {
      answer("200 OK");
    }
  }

  std::shared_ptr<FakeHost> host_;
  bool closes_ = false;  ///< True to close the connection after the answer.
  std::string in_;
  std::string out_;
  std::string name_;
};

/// A client that is connected to the host.
struct Scene {
  explicit Scene(FtpLogin login = {.host = "host", .security = FtpSecurity::None, .user = "me", .password = "secret"})
      : client(std::move(login), [this](const std::string&, int port) -> std::unique_ptr<Link> {
          if (port == 21) {
            return std::make_unique<ControlLink>(host);
          }
          host->ports.push_back(port);
          return std::make_unique<DataLink>(host);
        }) {
    client.set_log([this](bool sent, const std::string& line) { log += (sent ? "> " : "< ") + line + "\n"; });
  }
  /// Connect, and wait.
  Scene& open() {
    client.open();
    return wait();
  }
  /// Wait for the end of an operation.
  Scene& wait() {
    for (int i = 0; i < 20000 && (client.state() == State::Starting || client.state() == State::Busy); ++i) {
      client.run(now);
    }
    return *this;
  }

  /// Keeps the content of a file that the client closes.
  struct Kept {
    std::string text;
    bool closed = false;
    bool good = false;
  };
  class KeptFile final : public TransferFile {
   public:
    explicit KeptFile(Kept& kept) : kept_(kept) {}
    std::optional<Bytes> read(std::size_t) override { return std::nullopt; }
    bool write(ByteView data) override {
      kept_.text.append(data.begin(), data.end());
      return true;
    }
    bool close(bool good) override {
      kept_.closed = true;
      kept_.good = good;
      return true;
    }

   private:
    Kept& kept_;
  };

  std::shared_ptr<FakeHost> host = std::make_shared<FakeHost>();
  std::string log;
  FtpClient::Clock::time_point now{std::chrono::hours(1)};
  FtpClient client;
};

Bytes bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

}  // namespace

TEST(ftp_replies) {
  FtpReplyReader reader;
  reader.add(bytes_of("150 One\r\n\r\n226-Two\r\n226-more\r\n 226 text\n123 other\r\n226 End\r\n230"));
  auto reply = reader.next();
  CHECK(reply && reply->code == 150 && reply->preliminary());
  reply = reader.next();
  CHECK(reply && reply->good() && reply->lines.size() == 5u);
  CHECK_EQ(reply->lines[3], "123 other");
  CHECK_EQ(reply->text(), "End");
  CHECK(!reader.next());
  reader.add(bytes_of("\r\n"));
  reply = reader.next();
  CHECK(reply && reply->code == 230 && reply->text().empty());
  reader.add(bytes_of("SSH-2.0-OpenSSH\r\n"));
  CHECK(!reader.next());
  CHECK(reader.failed());
}

TEST(ftp_ports_and_paths) {
  CHECK_EQ(epsv_port("Entering Extended Passive Mode (|||6446|)"), 6446);
  CHECK_EQ(epsv_port("(!!!1!)"), 1);
  CHECK_EQ(epsv_port("(|||70000|)"), 0);
  CHECK_EQ(epsv_port("(|||6446"), 0);
  CHECK_EQ(epsv_port("no port"), 0);
  CHECK_EQ(pasv_port("Entering Passive Mode (132,235,1,2,24,131)."), 24 * 256 + 131);
  CHECK_EQ(pasv_port("2 ways: 10,0,0,1,4,5"), 4 * 256 + 5);
  CHECK_EQ(pasv_port("(1,2,3,4,5)"), 0);
  CHECK_EQ(pasv_port("(1,2,3,4,500,6)"), 0);
  CHECK_EQ(quoted_path("\"/a \"\"b\"\"\" is it"), "/a \"b\"");
  CHECK_EQ(quoted_path("\"'IBMUSER.'\" is the working directory"), "'IBMUSER.'");
  CHECK_EQ(quoted_path("none"), "");
}

TEST(ftp_facts) {
  const auto list = read_ftp_facts(
      "type=cdir;modify=20270101101500; .\r\n"
      "Type=dir;Size=4096;Modify=20261231235959.123; my folder\r\n"
      "type=file;size=12;modify=20270101101500;UNIX.mode=0644; a; b.txt\r\n");
  CHECK_EQ(list.size(), 2u);
  CHECK(list[0] == (FtpEntry{"my folder", true, {}, "2026-12-31 23:59"}));
  CHECK(list[1] == (FtpEntry{"a; b.txt", false, 12, "2027-01-01 10:15"}));
}

TEST(ftp_list_of_unix) {
  const auto list = read_ftp_list(
      "total 12\r\n"
      "drwxr-xr-x    2 1000     1000         4096 Jan 01 15:57 my  folder\r\n"
      "-rw-r--r--    1 me       staff    10485760 Dec 31  2026  space.txt\r\n"
      "-rw-r--r--    1 me       12 Dec  3  2026 no group\r\n"
      "lrwxrwxrwx    1 me       staff          11 Jan 01 15:57 link -> target dir\r\n"
      "-rw-r--r--    1 me       staff          11 2026-12-31 15:57 iso\r\n"
      "drwxr-xr-x    2 me       staff        4096 Jan 01 15:57 ..\r\n");
  CHECK_EQ(list.size(), 5u);
  CHECK(list[0] == (FtpEntry{"my  folder", true, {}, "Jan 01 15:57"}));
  CHECK(list[1] == (FtpEntry{" space.txt", false, 10485760, "Dec 31 2026"}));
  CHECK(list[2] == (FtpEntry{"no group", false, 12, "Dec 3 2026"}));
  CHECK(list[3] == (FtpEntry{"link", false, {}, "Jan 01 15:57"}));
  CHECK(list[4] == (FtpEntry{"iso", false, 11, "2026-12-31 15:57"}));
}

TEST(ftp_list_of_other_hosts) {
  const auto windows = read_ftp_list("01-02-27  03:04PM       <DIR>          my dir\r\n01-02-2027  03:04AM  1234 a b.txt\r\n");
  CHECK_EQ(windows.size(), 2u);
  CHECK(windows[0] == (FtpEntry{"my dir", true, {}, "01-02-27 03:04PM"}));
  CHECK(windows[1] == (FtpEntry{"a b.txt", false, 1234, "01-02-2027 03:04AM"}));

  const auto ibm_i = read_ftp_list(
      "ME            77824 01/02/27 10:11:12 *FILE      CUSTOMERS.FILE\r\n"
      "ME                                    *MEM       CUSTOMERS.FILE/MAY.MBR\r\n"
      "QSYS          40960 01/02/27 10:11:12 *DIR       home/\r\n");
  CHECK_EQ(ibm_i.size(), 3u);
  CHECK(ibm_i[0] == (FtpEntry{"CUSTOMERS.FILE", false, 77824, "01/02/27 10:11:12"}));
  CHECK(ibm_i[1] == (FtpEntry{"CUSTOMERS.FILE/MAY.MBR", false, {}, ""}));
  CHECK(ibm_i[2] == (FtpEntry{"home", true, {}, "01/02/27 10:11:12"}));

  const auto data_sets = read_ftp_list(
      "Volume Unit    Referred Ext Used Recfm Lrecl BlkSz Dsorg Dsname\r\n"
      "WRK001 3390   2027/01/02  1   15  FB      80 27920  PO  TEST.CNTL\r\n"
      "WRK001 3390   2027/01/02  1    1  FB      80 27920  PS  TEST.DATA\r\n"
      "Migrated                                                OLD.DATA\r\n"
      "Pseudo Directory                                        MORE\r\n");
  CHECK_EQ(data_sets.size(), 4u);
  CHECK(data_sets[0] == (FtpEntry{"TEST.CNTL", true, {}, "2027/01/02"}));
  CHECK(data_sets[1] == (FtpEntry{"TEST.DATA", false, {}, "2027/01/02"}));
  CHECK(data_sets[2] == (FtpEntry{"OLD.DATA", false, {}, ""}));
  CHECK(data_sets[3] == (FtpEntry{"MORE", true, {}, ""}));

  const auto members = read_ftp_list(
      " Name     VV.MM   Created       Changed      Size  Init   Mod   Id\r\n"
      "PAY       01.02 2026/12/30 2027/01/02 10:11    20    18     0 ME\r\n"
      "LOADED\r\n");
  CHECK_EQ(members.size(), 2u);
  CHECK(members[0] == (FtpEntry{"PAY", false, {}, "2027/01/02 10:11"}));
  CHECK(members[1] == (FtpEntry{"LOADED", false, {}, ""}));

  const auto jobs = read_ftp_list("JOBNAME  JOBID    OWNER    STATUS CLASS\r\nMEA      JOB00012 ME       OUTPUT A        RC=0000\r\n");
  CHECK_EQ(jobs.size(), 1u);
  CHECK_EQ(jobs[0].name, "JOB00012");

  const auto names = read_ftp_list("one file\r\ntwo\r\n");
  CHECK_EQ(names.size(), 2u);
  CHECK_EQ(names[0].name, "one file");
}

TEST(ftp_log_in) {
  Scene scene;
  scene.host->answers["FEAT"] = "211-Features\r\n UTF8\r\n MLST type*;size*;\r\n211 End";
  scene.open();
  CHECK(scene.client.state() == State::Ready);
  CHECK(scene.client.good());
  CHECK_EQ(scene.client.folder(), "/home/a \"b\"");
  CHECK(scene.host->commands ==
        (std::vector<std::string>{"USER me", "PASS secret", "FEAT", "OPTS UTF8 ON", "PWD"}));
  CHECK(scene.log.find("secret") == std::string::npos);
  CHECK(scene.log.find("> PASS ****") != std::string::npos);

  scene.host->list = "type=file;size=5; \xc3\xa4.txt\r\n";
  scene.client.list();
  scene.wait();
  CHECK_EQ(scene.host->commands.back(), "MLSD");
  CHECK_EQ(scene.client.entries().at(0).name, "\xc3\xa4.txt");
}

TEST(ftp_log_in_errors) {
  Scene password;
  password.host->answers["PASS"] = "530 Not correct";
  password.open();
  CHECK(password.client.state() == State::Failed);
  CHECK_EQ(password.client.message(), "The host did not accept the user ID and the password. Not correct");

  // Without TLS, the program must not send the password.
  Scene plain({.host = "host", .user = "me", .password = "secret"});
  plain.host->answers["AUTH"] = "502 Unknown";
  plain.open();
  CHECK(plain.client.state() == State::Failed);
  CHECK(plain.host->commands == (std::vector<std::string>{"AUTH TLS"}));

  Scene account;
  account.host->answers["PASS"] = "332 Account";
  account.open();
  CHECK(account.client.state() == State::Failed);

  Scene silent;
  silent.host->answers["USER"] = "";
  silent.client.open();
  silent.client.run(silent.now);
  for (int i = 0; i < 1000; ++i) {
    silent.client.run(silent.now);
  }
  silent.client.run(silent.now + std::chrono::seconds(61));
  CHECK(silent.client.state() == State::Failed);
  CHECK_EQ(silent.client.message(), "The host does not answer.");
}

TEST(ftp_refuses_and_closes) {
  Scene scene;
  scene.open();
  scene.host->answers["LIST"] = "522 Not permitted";
  scene.host->close_after = "LIST";
  scene.client.list();
  scene.wait().client.run(scene.now);
  CHECK(scene.client.state() == State::Failed);
  CHECK_EQ(scene.client.message(), "The host closed the connection. The last answer of the host: Not permitted");
}

TEST(ftp_transfers) {
  Scene scene;
  scene.open();
  std::string data(300000, ' ');
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<char>(i * 7 + i / 253);
  }
  scene.client.send("big file", std::make_unique<MemoryFile>(data), false);
  scene.wait();
  CHECK(scene.client.good());
  CHECK_EQ(scene.client.bytes(), 300000u);
  CHECK(scene.host->files["big file"] == data);

  Scene::Kept kept;
  scene.client.receive("big file", std::make_unique<Scene::KeptFile>(kept), false);
  scene.wait();
  CHECK(scene.client.good() && kept.good);
  CHECK(kept.text == data);
  CHECK(scene.host->ports == (std::vector<int>{6446, 6446}));

  // The host gets CR LF at the end of each line.
  scene.client.send("text", std::make_unique<MemoryFile>("a\nb\r\nc", 2), true);
  scene.wait();
  CHECK_EQ(scene.host->files["text"], "a\r\nb\r\nc");
  const auto count = std::ranges::count(scene.host->commands, "TYPE I");
  CHECK_EQ(count, 1);
}

TEST(ftp_transfer_errors) {
  Scene scene;
  scene.open();
  Scene::Kept kept;
  scene.client.receive("absent", std::make_unique<Scene::KeptFile>(kept), false);
  scene.wait();
  CHECK(!scene.client.good());
  CHECK(kept.closed && !kept.good);
  CHECK_EQ(scene.client.message(), "No such file");
  CHECK(scene.client.state() == State::Ready);

  // A name must not contain a second command.
  const auto commands = scene.host->commands.size();
  scene.client.make_folder("a\r\nDELE b");
  CHECK(!scene.client.good());
  CHECK_EQ(scene.host->commands.size(), commands);
  scene.client.command("RETR x");
  CHECK(!scene.client.good());
  CHECK_EQ(scene.host->commands.size(), commands);

  // An old host does not have EPSV.
  scene.host->answers["EPSV"] = "500 Unknown";
  scene.host->answers["PASV"] = "227 Passive (10,9,8,7,1,2)";
  scene.host->files["f"] = "data";
  for (int i = 0; i < 2; ++i) {
    Scene::Kept text;
    scene.client.receive("f", std::make_unique<Scene::KeptFile>(text), false);
    scene.wait();
    CHECK_EQ(text.text, "data");
  }
  CHECK_EQ(scene.host->ports.back(), 258);
  CHECK_EQ(std::ranges::count(scene.host->commands, "EPSV"), 2);  // One is from the absent file.

  Scene::Kept half;
  scene.host->files["f"] = std::string(100000, 'x');
  scene.client.receive("f", std::make_unique<Scene::KeptFile>(half), false);
  while (scene.client.bytes() == 0) {
    scene.client.run(scene.now);
  }
  scene.client.stop();
  scene.wait();
  CHECK(!scene.client.good() && half.closed && !half.good);
  CHECK_EQ(scene.client.message(), "You stopped the transfer.");
}

TEST(ftp_operations) {
  Scene scene;
  scene.open();
  scene.host->commands.clear();
  scene.client.rename("a", "b");
  scene.wait().client.make_folder("c");
  scene.wait().client.remove({.name = "d", .folder = true});
  scene.wait().client.remove({.name = "e"});
  scene.wait().client.change_folder("f");
  scene.wait().client.go_up();
  scene.wait().client.command("SITE RECFM=FB");
  scene.wait();
  CHECK(scene.client.good());
  CHECK(scene.host->commands == (std::vector<std::string>{"RNFR a", "RNTO b", "MKD c", "RMD d", "DELE e", "CWD f",
                                                          "PWD", "CDUP", "PWD", "SITE RECFM=FB", "PWD"}));
}

TEST(ftp_text) {
  FtpText text;
  const Bytes first = text.to_line_feeds(bytes_of("a\r\nb\r"), false);
  const Bytes second = text.to_line_feeds(bytes_of("\nc\rd\r"), true);
  CHECK_EQ(std::string(first.begin(), first.end()) + std::string(second.begin(), second.end()), "a\nb\nc\rd\r");
}

TEST(ftp_names) {
  CHECK_EQ(safe_file_name("../../etc/passwd"), "passwd");
  CHECK_EQ(safe_file_name("a\\b:c?.txt"), "b_c_.txt");
  CHECK_EQ(safe_file_name("'ME.SRC(PAY)'"), "ME.SRC(PAY)");
  CHECK_EQ(safe_file_name("con.txt"), "_con.txt");
  CHECK_EQ(safe_file_name("LPT1"), "_LPT1");
  CHECK_EQ(safe_file_name(".."), "_");
  CHECK(is_text_name("a.TXT"));
  CHECK(!is_text_name("a.bin"));
  CHECK(!is_text_name("txt"));
}
