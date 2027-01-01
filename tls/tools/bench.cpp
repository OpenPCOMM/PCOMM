// SPDX-License-Identifier: AGPL-3.0-only
// Measures the start of TLS and the speed of the data, with a host in the
// same program. The results contain the time of the host.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

#include "../tests/issuer_store.h"
#include "../tests/test_host.h"
#include "openpcomm/tls_link.h"
#include "tls_engine.h"

using namespace openpcomm;
using namespace openpcomm::test_host;
using Clock = std::chrono::steady_clock;

namespace {

/// Return the milliseconds after a time.
double since(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

/// Measure one library and write the result.
/// @param name     The name for the output.
/// @param factory  Makes the code that does TLS.
/// @param tls13    False for a host with only TLS 1.2.
void measure(const char* name, const TlsLink::EngineFactory& factory, bool tls13) {
  constexpr int kStarts = 20, kBlocks = 200;
  constexpr std::size_t kBlock = 16000;
  Identity identity({.name = "host.example", .issuer = &TrustedAuthority::get().identity});
  const TlsSettings settings = TrustedAuthority::get().store.use({.start = TlsStart::Immediate});
  std::vector<double> starts;
  double data_time = 0;
  for (int i = 0; i < kStarts; ++i) {
    auto* below = new HostLink({.identity = &identity, .tls13 = tls13});
    TlsLink link(std::unique_ptr<Link>(below), settings, "host.example", factory);
    const auto start = Clock::now();
    link.open();
    while (link.state() == LinkState::Connecting) {
      link.poll();
    }
    starts.push_back(since(start));
    if (link.state() != LinkState::Open) {
      std::printf("%s: %s\n", name, link.error().c_str());
      return;
    }
    if (i == 0) {
      const std::string block(kBlock, 'x');
      const auto data_start = Clock::now();
      for (int j = 0; j < kBlocks; ++j) {
        below->host().send(block);
        for (std::size_t size = 0; size < kBlock;) {
          size += link.poll().size();
        }
      }
      data_time = since(data_start);
    }
  }
  std::ranges::sort(starts);
  std::printf("%-8s %s  start %6.2f ms  data %6.1f MB/s\n", name, tls13 ? "TLS 1.3" : "TLS 1.2", starts[kStarts / 2],
              kBlocks * kBlock / data_time / 1000);
}

}  // namespace

int main() {
  for (const bool tls13 : {false, true}) {
    measure("mbedTLS", make_mbedtls_engine, tls13);
#ifdef _WIN32
    measure("Windows", make_windows_engine, tls13);
#endif
  }
}
