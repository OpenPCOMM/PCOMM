// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the TCP link, with a server in the same program, and for the
// connection, with a link that the test controls.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <functional>
#include <thread>

#include "openpcomm/connection.h"
#include "openpcomm/datagram_port.h"
#include "openpcomm/session3270.h"
#include "openpcomm/stream_port.h"
#include "openpcomm/tcp_link.h"
#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;

namespace {

/// A TCP server on this computer.
class Server {
 public:
  /// @param family  AF_INET or AF_INET6.
  explicit Server(int family) : listener_(::socket(family, SOCK_STREAM, 0)) {
    sockaddr_storage address{};
    address.ss_family = static_cast<sa_family_t>(family);
    if (family == AF_INET) {
      reinterpret_cast<sockaddr_in&>(address).sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    } else {
      reinterpret_cast<sockaddr_in6&>(address).sin6_addr = in6addr_loopback;
    }
    socklen_t size = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
    ok_ = ::bind(listener_, reinterpret_cast<sockaddr*>(&address), size) == 0 && ::listen(listener_, 1) == 0;
    ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
    port_ = ntohs(family == AF_INET ? reinterpret_cast<sockaddr_in&>(address).sin_port
                                    : reinterpret_cast<sockaddr_in6&>(address).sin6_port);
  }
  ~Server() {
    hang_up();
    ::close(listener_);
  }
  /// Return false if this computer does not have the address family.
  bool ok() const { return ok_; }
  int port() const { return port_; }
  void accept() { client_ = ::accept(listener_, nullptr, nullptr); }
  void send(const std::string& text) { CHECK(::write(client_, text.data(), text.size()) > 0); }
  std::string read() {
    char buffer[65536];
    const auto count = ::read(client_, buffer, sizeof buffer);
    return {buffer, static_cast<std::size_t>(std::max<ssize_t>(count, 0))};
  }
  void hang_up() {
    if (client_ >= 0) {
      ::close(client_);
      client_ = -1;
    }
  }

 private:
  int listener_;
  int client_ = -1;
  int port_ = 0;
  bool ok_ = false;
};

/// Call poll() until a condition is true, for 5 seconds or less.
/// @return The data that arrived.
std::string poll_until(Link& link, const std::function<bool(const std::string&)>& ready) {
  std::string out;
  for (int i = 0; i < 1000 && !ready(out); ++i) {
    const auto data = link.poll();
    out.append(data.begin(), data.end());
    std::this_thread::sleep_for(5ms);
  }
  CHECK(ready(out));
  return out;
}

/// Return the bytes of a text.
Bytes bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

/// A link that the test controls.
class FakeLink : public Link {
 public:
  void open() override {
    ++opened;
    set_state(LinkState::Connecting);
  }
  void close() override { set_state(LinkState::Closed); }
  std::vector<std::uint8_t> poll() override { return std::exchange(incoming, {}); }
  void send(std::span<const std::uint8_t> data) override { append(sent, data); }
  /// Change the state, as the network does.
  void become(LinkState state, std::string error = {}) { set_state(state, std::move(error)); }

  int opened = 0;
  Bytes incoming;
  Bytes sent;
};

/// A connection with a FakeLink.
struct Fixture {
  FakeLink* link = new FakeLink;
  Connection connection;
  Connection::Clock::time_point now{};
  explicit Fixture(bool reconnect)
      : connection(std::unique_ptr<Link>(link), std::make_unique<Session3270>(Session3270::Options{}), reconnect) {}
  Inhibit inhibit() { return connection.session().info().inhibit; }
};

}  // namespace

TEST(tcp_link_sends_and_receives) {
  for (const auto& [family, name] : {std::pair{AF_INET, "127.0.0.1"}, std::pair{AF_INET6, "::1"}}) {
    Server server(family);
    if (!server.ok()) {
      std::cout << "note: this computer has no address " << name << "\n";
      continue;
    }
    TcpLink link(name, server.port());
    link.open();
    CHECK(link.state() == LinkState::Connecting);
    // Data that comes before the connection opens goes into the queue.
    link.send(bytes_of("early"));
    poll_until(link, [&](auto&) { return link.state() == LinkState::Open; });
    server.accept();
    CHECK_EQ(server.read(), "early");
    server.send("hello");
    CHECK_EQ(poll_until(link, [](auto& data) { return data.size() == 5; }), "hello");
    server.send("bye");
    server.hang_up();
    CHECK_EQ(poll_until(link, [&](auto&) { return link.state() == LinkState::Failed; }), "bye");
    CHECK_EQ(link.error(), "The host closed the connection.");
  }
}

TEST(tcp_link_ends_one_direction) {
  Server server(AF_INET);
  TcpLink link("127.0.0.1", server.port());
  CHECK(link.other_port(1) == nullptr);
  link.open();
  poll_until(link, [&](auto&) { return link.state() == LinkState::Open; });
  server.accept();
  link.send(bytes_of("all"));
  link.finish();
  CHECK_EQ(server.read(), "all");
  CHECK_EQ(server.read(), "");  // The end of the data.
  server.send("answer");
  CHECK_EQ(poll_until(link, [](auto& data) { return data.size() == 6; }), "answer");
  CHECK(!link.ended());
  server.hang_up();
  poll_until(link, [&](auto&) { return link.state() == LinkState::Failed; });
  CHECK(link.ended());
}

TEST(tcp_link_uses_the_same_address) {
  Server first(AF_INET), second(AF_INET);
  TcpLink link("localhost", first.port());
  link.open();
  poll_until(link, [&](auto&) { return link.state() == LinkState::Open; });
  const auto other = link.other_port(second.port());
  CHECK(other != nullptr);
  other->open();
  poll_until(*other, [&](auto&) { return other->state() == LinkState::Open; });
  second.accept();
  other->send(bytes_of("data"));
  CHECK_EQ(second.read(), "data");
}

TEST(tcp_link_sends_large_data) {
  Server server(AF_INET);
  TcpLink link("localhost", server.port());
  link.open();
  poll_until(link, [&](auto&) { return link.state() == LinkState::Open; });
  server.accept();
  const std::size_t size = 8 * 1024 * 1024;
  link.send(Bytes(size, 'x'));
  std::size_t received = 0;
  while (received < size) {
    received += server.read().size();
    link.poll();
  }
  CHECK_EQ(received, size);
}

TEST(tcp_link_reports_errors) {
  int port = 0;
  {
    Server server(AF_INET);
    port = server.port();
  }
  TcpLink refused("127.0.0.1", port);
  refused.open();
  poll_until(refused, [&](auto&) { return refused.state() == LinkState::Failed; });
  CHECK_EQ(refused.error(), "The host refused the connection.");
  TcpLink unknown("name.invalid", 23);
  unknown.open();
  poll_until(unknown, [&](auto&) { return unknown.state() == LinkState::Failed; });
  CHECK_EQ(unknown.error(), "The host name name.invalid has no address.");
  // A close while the thread looks for the name is safe.
  TcpLink closed("localhost", 23);
  closed.open();
  closed.close();
  CHECK(closed.state() == LinkState::Closed);
}

TEST(connection_moves_data) {
  Fixture f(false);
  f.connection.connect();
  f.link->become(LinkState::Open);
  f.link->incoming = {255, 253, 24};
  CHECK(f.connection.run(f.now));
  CHECK_EQ(f.link->sent, (Bytes{255, 251, 24}));
  CHECK(!f.connection.run(f.now));
  // Without auto-reconnect, an error ends the connection.
  f.link->become(LinkState::Failed, "lost");
  CHECK(f.connection.run(f.now));
  CHECK_EQ(f.connection.error(), "lost");
  CHECK(!f.connection.wanted());
  CHECK(f.inhibit() == Inhibit::NotConnected);
  CHECK(!f.connection.run(f.now + 1h));
  CHECK_EQ(f.link->opened, 1);
}

TEST(connection_connects_again) {
  Fixture f(true);
  f.connection.connect();
  // The waits are 1, 2, 4 and then up to 60 seconds.
  for (const auto wait : {1s, 2s, 4s, 8s, 16s, 32s, 60s, 60s}) {
    const int opened = f.link->opened;
    f.link->become(LinkState::Failed, "no answer");
    f.connection.run(f.now);
    f.now += wait - 1ms;
    f.connection.run(f.now);
    CHECK_EQ(f.link->opened, opened);
    f.now += 1ms;
    f.connection.run(f.now);
    CHECK_EQ(f.link->opened, opened + 1);
  }
  // Data from the host sets the first wait again.
  f.link->become(LinkState::Open);
  f.link->incoming = {'x'};
  f.connection.run(f.now);
  CHECK_EQ(f.connection.error(), "");
  f.link->become(LinkState::Failed, "lost");
  f.connection.run(f.now);
  const int opened = f.link->opened;
  f.connection.run(f.now + 1s);
  CHECK_EQ(f.link->opened, opened + 1);
  // The user stops it.
  f.connection.disconnect();
  f.connection.run(f.now + 1h);
  CHECK_EQ(f.link->opened, opened + 1);
}

TEST(connection_finds_a_dead_host) {
  Fixture f(true);
  f.connection.session().set_keep_alive({KeepAlive::Method::TimingMark, 10s});
  f.connection.connect();
  f.link->become(LinkState::Open);
  f.connection.run(f.now);
  f.connection.run(f.now + 10s);
  CHECK_EQ(f.link->sent, (Bytes{255, 253, 6}));
  CHECK(f.connection.run(f.now + 20s));
  CHECK_EQ(f.connection.error(), "The host does not answer.");
  CHECK_EQ(f.link->opened, 2);
}

TEST(datagrams_go_between_two_ports) {
  // The two objects use different ports of this computer.
  UdpPort first("127.0.0.1", {42311}), second("127.0.0.1", {42312, 42313});
  first.open();
  second.open();
  const auto wait = [](auto condition) {
    for (int i = 0; i < 500 && !condition(); ++i) {
      std::this_thread::sleep_for(2ms);
    }
  };
  wait([&] { return first.poll().empty() && first.state() == LinkState::Open; });
  wait([&] { return second.poll().empty() && second.state() == LinkState::Open; });
  CHECK(first.state() == LinkState::Open && second.state() == LinkState::Open);
  std::vector<DatagramPort::Datagram> got;
  first.send(42313, Bytes{1, 2, 3});
  wait([&] { return !(got = second.poll()).empty(); });
  CHECK_EQ(got.size(), std::size_t{1});
  CHECK_EQ(got[0].port, 42313);
  CHECK(got[0].data == (Bytes{1, 2, 3}));
  // A second program cannot use the same port.
  UdpPort third("127.0.0.1", {42311});
  third.open();
  wait([&] { return third.poll().empty() && third.state() == LinkState::Failed; });
  CHECK_EQ(third.error(), "A different program uses the port.");
}

TEST(stream_port_connects_in_two_directions) {
  // The object accepts its own connection.
  TcpPort port("127.0.0.1", 42314);
  port.open();
  const auto wait = [](auto condition) {
    for (int i = 0; i < 500 && !condition(); ++i) {
      std::this_thread::sleep_for(2ms);
    }
  };
  wait([&] { return port.poll().empty() && port.state() == LinkState::Open; });
  CHECK(port.state() == LinkState::Open);
  CHECK(port.route().own == (Bytes{127, 0, 0, 1}));
  CHECK(port.route().other == (Bytes{127, 0, 0, 1}));
  const auto first = port.connect();
  std::vector<std::unique_ptr<Link>> accepted;
  wait([&] {
    first->poll();
    accepted = port.poll();
    return !accepted.empty();
  });
  CHECK_EQ(accepted.size(), std::size_t{1});
  Link& second = *accepted.at(0);
  CHECK(second.state() == LinkState::Open);
  first->send(Bytes{'a', 'b'});
  CHECK_EQ(poll_until(second, [&](const std::string& text) {
             first->poll();
             return text.size() == 2;
           }),
           "ab");
  second.send(Bytes{'c'});
  CHECK_EQ(poll_until(*first, [](const std::string& text) { return !text.empty(); }), "c");
  // The connection continues without the port.
  port.close();
  first->send(Bytes{'d'});
  CHECK_EQ(poll_until(second, [](const std::string& text) { return !text.empty(); }), "d");
}
