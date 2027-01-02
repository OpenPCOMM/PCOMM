// SPDX-License-Identifier: AGPL-3.0-only
// Each test connects a VT session to a second transfer, which is the host.
// The data goes through Telnet, as on a real connection.
#include "openpcomm/modem_transfer.h"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "openpcomm/session_factory.h"
#include "openpcomm/transfer_queue.h"
#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

using State = TransferJob::State;

/// A folder that the test deletes at its end. It has two folders: one for
/// the terminal and one for the host.
struct Folders {
  fs::path root;
  Folders() {
    static int number = 0;
    root = fs::temp_directory_path() / ("openpcomm-modem-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                                        "-" + std::to_string(++number));
    fs::create_directories(pc());
    fs::create_directories(host());
  }
  ~Folders() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
  fs::path pc() const { return root / "pc"; }
  fs::path host() const { return root / "host"; }
};

void write(const fs::path& path, const std::string& data) { std::ofstream(path, std::ios::binary) << data; }

std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

/// Return data with all bytes, and with many of the bytes that Telnet and
/// the protocols change.
std::string difficult(std::size_t size) {
  constexpr char kSpecial[] = {'\r', '\n', '\0', '\xff', '\x18', '\x11', '\x13', '\x1a', '*', '\r'};
  std::string out;
  unsigned value = 12345;
  for (std::size_t i = 0; i < size; ++i) {
    value = value * 1103515245 + 12345;
    out += i % 3 == 0 ? kSpecial[value / 65536 % sizeof kSpecial] : static_cast<char>(value >> 16);
  }
  return out;
}

/// Wakes the test when a thread of a transfer has data.
struct Bell {
  std::mutex mutex;
  std::condition_variable condition;
  bool rang = false;
  void ring() {
    const std::lock_guard lock(mutex);
    rang = true;
    condition.notify_one();
  }
  void wait() {
    std::unique_lock lock(mutex);
    condition.wait_for(lock, 20ms, [this] { return rang; });
    rang = false;
  }
};

/// Make a VT session.
/// @param find  True to find the start of a ZMODEM transfer.
std::unique_ptr<Session> make_vt(bool find) {
  Profile profile;
  profile.type = SessionType::DisplayVt;
  profile.vt.find_transfers = find;
#ifdef OPENPCOMM_SESSION_LIBRARY
  return make_session(profile);
#else
  return profile.make_session();
#endif
}

/// The line between a session and the host.
struct Line {
  Bell bell;
  std::unique_ptr<Session> owner;
  Session& session;
  std::unique_ptr<ModemTransfer> host;
  Bytes typed;              ///< The bytes of the session before the host program started.
  bool after_return = false;
  bool command_next = false;

  explicit Line(bool find = false) : owner(make_vt(find)), session(*owner) {
    session.connected({});
    session.receive(Bytes{0xff, 0xfb, 0x01, 0xff, 0xfb, 0x03}, {});
    session.take_output();
  }

  ModemTransfer::Options options(ModemProtocol protocol, bool send, const fs::path& folder,
                                 const std::vector<std::string>& names) const {
    ModemTransfer::Options out;
    out.protocol = protocol;
    out.send = send;
    for (const std::string& name : names) {
      out.files.push_back((folder / name).string());
    }
    out.folder = folder.string();
    out.name = names.empty() ? "" : names[0];
    return out;
  }
  void start_host(const ModemTransfer::Options& host_options) {
    host = std::make_unique<ModemTransfer>(host_options, [this] { bell.ring(); });
  }
  std::unique_ptr<ModemTransfer> transfer(ModemTransfer::Options own) {
    return std::make_unique<ModemTransfer>(std::move(own), [this] { bell.ring(); });
  }

  /// Move the data that is ready in the two directions. The host removes and
  /// adds the codes of Telnet.
  /// @return True if there was data.
  bool move() {
    session.tick(Session::Clock::now());
    session.send_transfer_data(4096);
    Bytes data;
    for (const std::uint8_t byte : session.take_output()) {
      if (command_next || byte != 0xff) {
        if (!(after_return && byte == 0) && !(after_return && byte == '\n')) {
          data.push_back(byte);  // As a host that changes CR LF to CR.
        }
        after_return = byte == '\r';
        command_next = false;
      } else {
        command_next = true;
      }
    }
    if (host == nullptr) {
      append(typed, data);
      return !data.empty();
    }
    host->receive(data);
    host->tick(Session::Clock::now());
    Bytes line;
    for (const std::uint8_t byte : host->take_output(4096)) {
      line.push_back(byte);
      if (byte == 0xff || byte == '\r') {
        line.push_back(byte == 0xff ? 0xff : 0);
      }
    }
    if (!line.empty()) {
      session.receive(line, Session::Clock::now());
    }
    return !data.empty() || !line.empty();
  }
  /// Do the transfer until its end.
  /// @return False if it takes too much time.
  bool run(TransferJob& job) {
    const auto end = std::chrono::steady_clock::now() + 30s;
    while (!job.finished() || (host != nullptr && !host->finished())) {
      if (std::chrono::steady_clock::now() > end) {
        return false;
      }
      const bool moved = move();
      job.tick(Session::Clock::now());
      if (!moved) {
        bell.wait();
      }
    }
    return true;
  }
};

constexpr ModemProtocol kAll[] = {ModemProtocol::Xmodem, ModemProtocol::Xmodem1k, ModemProtocol::Ymodem,
                                  ModemProtocol::YmodemG, ModemProtocol::Zmodem, ModemProtocol::Kermit};

}  // namespace

TEST(modem_files_are_equal) {
  // XMODEM has no length, thus the last block of the file is full here.
  const std::string first = difficult(40 * 1024), second = difficult(777), empty;
  for (const ModemProtocol protocol : kAll) {
    for (const bool send : {true, false}) {
      Folders folders;
      const fs::path from = send ? folders.pc() : folders.host(), to = send ? folders.host() : folders.pc();
      const bool many = ModemTransfer::moves_many(protocol);
      std::vector<std::string> names = {"first.bin"};
      write(from / "first.bin", first);
      if (many) {
        names.insert(names.end(), {"second.txt", "empty"});
        write(from / "second.txt", second);
        write(from / "empty", empty);
      }
      Line line;
      line.start_host(line.options(protocol, !send, folders.host(), names));
      const auto own = line.options(protocol, send, folders.pc(), names);
      std::vector<TransferItem> items;
      for (const std::string& path : own.files) {
        items.push_back({path, "", ""});
      }
      if (!send) {
        items.resize(1);
      }
      TransferBatch batch(line.session, items, line.transfer(own));
      CHECK(line.run(batch));
      CHECK(read(to / "first.bin") == first);
      CHECK_EQ(batch.entries().size(), names.size());
      CHECK_EQ(batch.count(State::Complete), names.size());
      CHECK_EQ(batch.entries()[0].bytes, first.size());
      CHECK_EQ(batch.entries()[0].item.host, "first.bin");
      CHECK(fs::path(batch.entries()[0].item.local) == folders.pc() / "first.bin");
      if (many) {
        CHECK(read(to / "second.txt") == second);
        CHECK(fs::exists(to / "empty") && read(to / "empty").empty());
      }
    }
  }
}

TEST(modem_command_starts_the_host) {
  Folders folders;
  write(folders.pc() / "a", "text");
  Line line;
  auto own = line.options(ModemProtocol::Zmodem, true, folders.pc(), {"a"});
  own.command = ModemTransfer::usual_command(ModemProtocol::Zmodem, true, "");
  TransferBatch batch(line.session, {{"a", "", ""}}, line.transfer(own));
  line.move();
  const std::string typed(line.typed.begin(), line.typed.end());
  CHECK(typed.starts_with("rz -b\r"));
  line.start_host(line.options(ModemProtocol::Zmodem, false, folders.host(), {}));
  CHECK(line.run(batch));
  CHECK_EQ(read(folders.host() / "a"), "text");
  CHECK_EQ(ModemTransfer::usual_command(ModemProtocol::Zmodem, false, "a b"), "sz -b a b");
}

TEST(modem_host_starts_zmodem) {
  for (const bool send : {false, true}) {
    Folders folders;
    write((send ? folders.pc() : folders.host()) / "a", "text");
    Line line(true);
    line.start_host(line.options(ModemProtocol::Zmodem, !send, folders.host(), {"a"}));
    using Request = ZmodemDetector::Request;
    for (int i = 0; i < 100 && line.session.transfer_request() == Request::None; ++i) {
      line.bell.wait();
      line.move();
    }
    CHECK(line.session.transfer_request() == (send ? Request::HostReceives : Request::HostSends));
    TransferBatch batch(line.session, {{}},
                        line.transfer(line.options(ModemProtocol::Zmodem, send, folders.pc(), {"a"})));
    CHECK(line.session.transfer_request() == Request::None);
    CHECK(line.run(batch));
    CHECK_EQ(batch.count(State::Complete), 1u);
    CHECK_EQ(read((send ? folders.host() : folders.pc()) / "a"), "text");
  }
}

TEST(modem_old_file_stays) {
  Folders folders;
  write(folders.pc() / "a.txt", "old");
  write(folders.host() / "a.txt", "new");
  Line line;
  line.start_host(line.options(ModemProtocol::Ymodem, true, folders.host(), {"a.txt"}));
  TransferBatch batch(line.session, {{}}, line.transfer(line.options(ModemProtocol::Ymodem, false, folders.pc(), {})));
  CHECK(line.run(batch));
  CHECK_EQ(read(folders.pc() / "a.txt"), "old");
  CHECK_EQ(read(folders.pc() / "a (2).txt"), "new");
  CHECK(fs::path(batch.entries()[0].item.local).filename() == "a (2).txt");
}

TEST(modem_stop) {
  Folders folders;
  write(folders.host() / "a", difficult(4 * 1024 * 1024));
  Line line;
  line.start_host(line.options(ModemProtocol::Zmodem, true, folders.host(), {"a"}));
  TransferBatch batch(line.session, {{}}, line.transfer(line.options(ModemProtocol::Zmodem, false, folders.pc(), {})));
  for (int i = 0; i < 200 && batch.entries()[0].bytes == 0; ++i) {
    line.move();
    batch.tick(Session::Clock::now());
    line.bell.wait();
  }
  CHECK(batch.entries()[0].bytes > 0);
  batch.stop();
  CHECK(line.run(batch));
  CHECK_EQ(batch.count(State::Failed), 1u);
  CHECK_EQ(batch.entries()[0].message, "You stopped the transfer.");
  CHECK(line.host->state() == FileTransfer::State::Failed);
  CHECK(fs::is_empty(folders.pc()));
}

TEST(modem_connection_ends) {
  Folders folders;
  Line line;
  TransferBatch batch(line.session, {{}}, line.transfer(line.options(ModemProtocol::Kermit, false, folders.pc(), {})));
  line.session.disconnected();
  CHECK(batch.tick(Session::Clock::now()));
  CHECK(batch.finished());
  CHECK_EQ(batch.entries()[0].message, "The connection ended.");
  // A missing file is an error at the start.
  line.session.connected({});
  TransferBatch missing(line.session, {{}}, line.transfer(line.options(ModemProtocol::Zmodem, true, folders.pc(), {"none"})));
  line.session.tick(Session::Clock::now());
  CHECK(missing.tick(Session::Clock::now()));
  // A different library has a different message.
  CHECK(missing.entries()[0].state == State::Failed);
  CHECK(missing.entries()[0].message.ends_with(" none."));
}
