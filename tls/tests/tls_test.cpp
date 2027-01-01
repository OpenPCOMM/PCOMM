// SPDX-License-Identifier: AGPL-3.0-only
// Tests for secure connections, with a TLS host in the same program.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "issuer_store.h"
#include "openpcomm/kerberos.h"
#include "openpcomm/tls_link.h"
#include "test.h"
#include "test_host.h"
#include "tls_engine.h"

using namespace openpcomm;
using test_host::Host;
using test_host::HostLink;
using test_host::Identity;

namespace {

constexpr const char* kHostName = "host.example";

/// Return the bytes of a text.
Bytes bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

/// An engine to test, and its name.
struct Engine {
  const char* name;
  TlsLink::EngineFactory make;
};

/// Return the engines of this computer.
std::vector<Engine> engines() {
  std::vector<Engine> out = {{"mbedTLS", make_mbedtls_engine}};
#ifdef _WIN32
  if (make_windows_engine({}, kHostName)) {
    out.push_back({"Windows", make_windows_engine});
  } else {
    std::cout << "note: this Windows does not have TLS 1.2\n";
  }
#endif
  return out;
}

/// Return the authority that the tests trust.
Identity& authority() { return TrustedAuthority::get().identity; }

/// One connection between a TlsLink and a host in this program.
struct Pair {
  /// @param engine    The engine for the client.
  /// @param host      The settings of the host.
  /// @param settings  The settings of the client. The issuers come from the
  ///                  test authority.
  Pair(const Engine& engine, Host::Options host, TlsSettings settings = {.start = TlsStart::Immediate})
      : below(new HostLink(host, settings.start == TlsStart::Telnet)),
        link(std::unique_ptr<Link>(below), TrustedAuthority::get().store.use(settings), kHostName, engine.make) {}

  /// Move the bytes until nothing changes.
  /// @return The data from the host.
  std::string run() {
    std::string out;
    for (int i = 0; i < 12; ++i) {
      const Bytes data = link.poll();
      out.append(data.begin(), data.end());
    }
    return out;
  }

  HostLink* below;
  TlsLink link;
};

/// Connect with an incorrect certificate and examine the result.
/// @param options  The certificate of the host.
/// @param problem  The problem that the client must find.
void check_refused(const Identity::Options& options, TlsProblem problem) {
  Identity identity(options);
  for (const Engine& engine : engines()) {
    for (const bool tls13 : {false, true}) {
      Pair pair(engine, {.identity = &identity, .tls13 = tls13});
      pair.link.open();
      pair.link.send(bytes_of("password"));
      pair.run();
      CHECK_EQ(pair.link.info().library, engine.name);
      CHECK(pair.link.state() == LinkState::Failed);
      CHECK_EQ(static_cast<int>(pair.link.problem()), static_cast<int>(problem));
      CHECK_EQ(pair.link.error(), problem_text(problem, kHostName));
      CHECK(!pair.link.can_retry());
      CHECK_EQ(pair.below->host().received(), "");

      // The user can trust this certificate, but not a different one.
      const std::string fingerprint = pair.link.info().certificate.fingerprint;
      CHECK_EQ(fingerprint.size(), 64u);
      pair.link.trust(std::string(64, '0'));
      pair.link.open();
      pair.run();
      CHECK(pair.link.state() == LinkState::Failed);
      pair.link.trust(fingerprint);
      pair.link.open();
      pair.link.send(bytes_of("data"));
      pair.run();
      CHECK(pair.link.state() == LinkState::Open);
      CHECK(pair.link.info().trusted_by_user);
      CHECK_EQ(pair.below->host().received(), "data");
    }
  }
}

}  // namespace

TEST(tls_accepts_correct_certificate) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  for (const Engine& engine : engines()) {
    for (const bool tls13 : {false, true}) {
      Pair pair(engine, {.identity = &identity, .tls13 = tls13});
      pair.link.open();
      CHECK(pair.link.state() == LinkState::Connecting);
      pair.link.send(bytes_of("early"));
      pair.run();
      CHECK_EQ(pair.link.error(), "");
      CHECK(pair.link.state() == LinkState::Open);
      CHECK_EQ(pair.below->host().received(), "early");
      pair.below->host().send("hello");
      CHECK_EQ(pair.run(), "hello");

      const TlsInfo& info = pair.link.info();
      std::cout << "note: " << engine.name << ": " << info.protocol << " " << info.cipher << "\n";
      CHECK_EQ(info.library, engine.name);
      CHECK(!info.trusted_by_user);
      CHECK(info.certificate.subject.find(kHostName) != std::string::npos);
      CHECK(info.certificate.issuer.find("Test Authority") != std::string::npos);
      CHECK_EQ(info.certificate.names, kHostName);
      CHECK_EQ(info.certificate.valid_to, "2099-12-31");

      pair.below->host().send("bye");
      pair.below->host().close();
      CHECK_EQ(pair.run(), "bye");
      // Wine does not tell about the end of TLS, only about the end of the
      // network connection.
      pair.below->break_down("The host closed the connection.");
      pair.run();
      CHECK(pair.link.state() == LinkState::Failed);
      CHECK_EQ(pair.link.error(), "The host closed the connection.");
      CHECK(pair.link.can_retry());
    }
  }
}

TEST(tls_refuses_incorrect_certificates) {
  check_refused({.name = kHostName, .issuer = &authority(), .to = "20200201000000"}, TlsProblem::Expired);
  check_refused({.name = kHostName, .issuer = &authority(), .from = "20980101000000"}, TlsProblem::NotYetValid);
  check_refused({.name = "other.example", .issuer = &authority()}, TlsProblem::WrongName);
  check_refused({.name = kHostName}, TlsProblem::Untrusted);
  Identity stranger({.name = "Stranger", .authority = true});
  check_refused({.name = kHostName, .issuer = &stranger}, TlsProblem::Untrusted);
}

TEST(tls_moves_large_data) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  for (const Engine& engine : engines()) {
    Pair pair(engine, {.identity = &identity});
    pair.link.open();
    pair.run();
    std::string data(1'000'000, ' ');
    for (std::size_t i = 0; i < data.size(); ++i) {
      data[i] = static_cast<char>(i * 7 + i / 251);
    }
    pair.link.send(bytes_of(data));
    CHECK(pair.below->host().received() == data);
    pair.below->host().send(data);
    CHECK(pair.run() == data);
  }
}

TEST(tls_data_after_session_tickets) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  for (const Engine& engine : engines()) {
    Pair pair(engine, {.identity = &identity, .tickets = true});
    pair.link.open();
    for (int i = 0; i < 12 && !pair.below->host().open(); ++i) {
      pair.link.poll();
    }
    CHECK(pair.below->host().open());
    // The tickets and the data arrive at the same time. No more bytes come.
    pair.below->host().send("hello");
    const Bytes data = pair.link.poll();
    CHECK_EQ(std::string(data.begin(), data.end()), "hello");
  }
}

TEST(tls_continues_a_session) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  for (const Engine& engine : engines()) {
    for (const bool tls13 : {false, true}) {
      Pair first(engine, {.identity = &identity, .tls13 = tls13, .tickets = true});
      first.link.open();
      first.run();
      CHECK(first.link.session() != nullptr);

      // The host does not know its own tickets. Then a new session starts.
      Pair second(engine, {.identity = &identity, .tls13 = tls13, .tickets = true});
      second.link.resume(first.link.session());
      second.link.open();
      second.link.send(bytes_of("data"));
      second.run();
      CHECK(second.link.state() == LinkState::Open);
      CHECK_EQ(second.below->host().received(), "data");
    }
  }
}

TEST(tls_sends_certificate_of_user) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  Identity user({.name = "User One", .issuer = &authority()});
  const std::filesystem::path path = std::filesystem::temp_directory_path() / "openpcomm-tls-test.pem";
  std::ofstream(path) << user.pem();
  const Engine engine = engines().front();
  for (const bool tls13 : {false, true}) {
    Pair pair(engine, {.identity = &identity, .client_issuer = &authority().certificate(), .tls13 = tls13},
              {.start = TlsStart::Immediate, .client_certificate = "file:" + path.string()});
    pair.link.open();
    pair.run();
    CHECK(pair.link.state() == LinkState::Open);
    CHECK_EQ(pair.below->host().client_name(), "CN=User One, O=OpenPCOMM Test");
  }
  std::filesystem::remove(path);

  // Without a certificate, the host ends the connection.
  Pair pair(engine, {.identity = &identity, .client_issuer = &authority().certificate(), .tls13 = false});
  pair.link.open();
  pair.run();
  CHECK(!pair.below->host().open());
  pair.below->break_down("The network failed.");
  pair.run();
  CHECK(pair.link.state() == LinkState::Failed);
  // A file that is not there.
  Pair missing(engine, {.identity = &identity}, {.start = TlsStart::Immediate, .client_certificate = "file:no-such-file"});
  missing.link.open();
  missing.run();
  CHECK_EQ(static_cast<int>(missing.link.problem()), static_cast<int>(TlsProblem::Settings));
  CHECK(!missing.link.can_retry());
}

/// A certificate and its private key for these tests only. The password of
/// the key is "secret".
constexpr const char* kProtectedKey = R"(-----BEGIN CERTIFICATE-----
MIIBWzCCAQKgAwIBAgIBAjAKBggqhkjOPQQDAjAsMREwDwYDVQQDDAhVc2VyIFR3
bzEXMBUGA1UECgwOT3BlblBDT01NIFRlc3QwIBcNMjAwMTAxMDAwMDAwWhgPMjEy
MDAxMDEwMDAwMDBaMCwxETAPBgNVBAMMCFVzZXIgVHdvMRcwFQYDVQQKDA5PcGVu
UENPTU0gVGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABOM/by/Zon2afdKL
6cAJ0KAUZEQXo/EkJps6YVZ4CVTSR/KUXqRR/JUkuotre8qirSW4Su541Q7aJOlY
VO0OZ0OjEzARMA8GA1UdEwEB/wQFMAMBAf8wCgYIKoZIzj0EAwIDRwAwRAIgSxVa
DYZYHWjCC+yEhCtZDC3fSwf23IUuE7vApm6eHfQCIDfydKxvagyv23TbDu7L5LvA
VkYRlMJ7BSGgEEK1FjNT
-----END CERTIFICATE-----
-----BEGIN ENCRYPTED PRIVATE KEY-----
MIH0MF8GCSqGSIb3DQEFDTBSMDEGCSqGSIb3DQEFDDAkBBCuTDf3Mbu8cgeyq9DE
kjYcAgIIADAMBggqhkiG9w0CCQUAMB0GCWCGSAFlAwQBKgQQNSvZ+eVHhkV8mqBT
ABmB9wSBkK2+zo2fAiaojbpQEg3jEWMgdhy0BAdVPTK4t7YgC+JPGp+cywKjZxmF
iAo64bwnH6s41Frde0bVfOGe1m5Ojrx32yIVgPu7S2OKir/Z0Ep7V6l5BRI9Wwvk
55jKBW7atb2Q/gEHz/P+cSGctJQ5gEuniJviCVLPrJZfq/wyNFnvriao4qwN1Zvg
cvZmbqjsTA==
-----END ENCRYPTED PRIVATE KEY-----
)";

TEST(tls_key_file_with_password) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  // The name of the file has a character that is not ASCII.
  const std::filesystem::path path = std::filesystem::temp_directory_path() / u8"openpcomm-tls-t\u00ebst.pem";
  std::ofstream(path) << kProtectedKey;
  const std::u8string name = path.u8string();
  const std::string text(name.begin(), name.end());
  CHECK(key_file_needs_password(text));
  CHECK(!key_file_needs_password("no-such-file"));
  mbedtls_x509_crt issuer;
  mbedtls_x509_crt_init(&issuer);
  CHECK(mbedtls_x509_crt_parse(&issuer, reinterpret_cast<const unsigned char*>(kProtectedKey),
                               std::strlen(kProtectedKey) + 1) >= 0);
  const Engine engine = engines().front();
  for (const bool correct : {false, true}) {
    Pair pair(engine, {.identity = &identity, .client_issuer = &issuer},
              {.start = TlsStart::Immediate, .client_certificate = "file:" + text});
    pair.link.set_key_password(correct ? "secret" : "wrong");
    pair.link.open();
    pair.run();
    CHECK_EQ(static_cast<int>(pair.link.problem()), static_cast<int>(correct ? TlsProblem::None : TlsProblem::Settings));
    CHECK_EQ(pair.below->host().client_name(), correct ? "CN=User Two, O=OpenPCOMM Test" : "");
  }
  mbedtls_x509_crt_free(&issuer);
  std::filesystem::remove(path);
}

TEST(kerberos_ticket_without_an_account) {
  // The computer for the tests has no account of a network.
  const KerberosTicket ticket = kerberos_ticket("krbsrv400", "HOST.example");
  CHECK(ticket.data.empty());
  CHECK(!ticket.error.empty());
}

TEST(tls_starts_with_telnet) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  for (const Engine& engine : engines()) {
    Pair pair(engine, {.identity = &identity}, {.start = TlsStart::Telnet});
    pair.link.open();
    pair.link.send(bytes_of("data"));
    pair.run();
    CHECK(pair.link.state() == LinkState::Open);
    // WILL START_TLS, then SB START_TLS FOLLOWS SE. All other data is secure.
    CHECK_EQ(pair.below->clear_text, (Bytes{255, 251, 46, 255, 250, 46, 1, 255, 240}));
    CHECK_EQ(pair.below->host().received(), "data");
  }
}

TEST(tls_with_telnet_needs_the_host) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  const Engine engine = engines().front();
  {
    // DONT START_TLS
    Pair pair(engine, {.identity = &identity}, {.start = TlsStart::Telnet});
    pair.below->telnet_answer = {255, 254, 46};
    pair.link.open();
    pair.link.send(bytes_of("password"));
    pair.run();
    CHECK(pair.link.state() == LinkState::Failed);
    CHECK_EQ(pair.link.error(), "The host does not have a secure connection on this port.");
    CHECK_EQ(pair.below->clear_text, (Bytes{255, 251, 46}));
  }
  {
    // Data and other options before TLS: no answer, and the session does
    // not see them.
    Pair pair(engine, {.identity = &identity}, {.start = TlsStart::Telnet});
    pair.below->telnet_answer = {255, 253, 24, 'h', 'i', 255, 251, 1};
    pair.link.open();
    CHECK_EQ(pair.run(), "");
    CHECK(pair.link.state() == LinkState::Connecting);
    CHECK_EQ(pair.below->clear_text, (Bytes{255, 251, 46}));
  }
}

TEST(tls_finds_host_without_tls) {
  /// A host that sends Telnet options.
  class PlainLink : public Link {
   public:
    void open() override { set_state(LinkState::Open); }
    void close() override { set_state(LinkState::Closed); }
    Bytes poll() override { return {255, 253, 24}; }
    void send(std::span<const std::uint8_t>) override {}
  };
  for (const Engine& engine : engines()) {
    TlsLink link(std::make_unique<PlainLink>(), {.start = TlsStart::Immediate}, kHostName, engine.make);
    link.open();
    link.poll();
    CHECK(link.state() == LinkState::Failed);
    CHECK_EQ(link.error(), "The host does not use TLS on this port. Examine the port, or start TLS with Telnet.");
  }
}

TEST(tls_tells_about_broken_network) {
  Identity identity({.name = kHostName, .issuer = &authority()});
  Pair pair(engines().front(), {.identity = &identity});
  pair.link.open();
  pair.link.poll();
  pair.below->break_down("The network failed.");
  pair.link.poll();
  CHECK_EQ(pair.link.error(), "The host closed the connection before TLS started. The network failed.");
  pair.link.open();
  pair.run();
  CHECK(pair.link.state() == LinkState::Open);
  pair.below->break_down("The network failed.");
  pair.link.poll();
  CHECK_EQ(pair.link.error(), "The network failed.");
}
