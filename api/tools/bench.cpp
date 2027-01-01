// SPDX-License-Identifier: AGPL-3.0-only
// Measures the requests that programs send often. A program that waits asks
// the emulator 50 times each second.
#include "api_host.h"
#include "measure.h"
#include "openpcomm/api_client.h"
#include "openpcomm/dde_topic.h"

using namespace openpcomm;

namespace {

/// Return a Write command that fills a screen with fields of 20 positions.
std::string full_screen(int size) {
  std::string out = "f5 c3";
  for (int position = 0; position < size; ++position) {
    out += position % 20 == 0 ? " 1d 60" : " c1";
  }
  return out;
}

/// Gives the emulator to the DDE conversations.
class BenchDde : public DdeSystem {
 public:
  explicit BenchDde(test::TestEmulator& emulator) : emulator_(emulator) {}
  ApiTransport& transport() override { return emulator_; }
  std::uint64_t new_client() override { return 9; }
  const PcCodePage& code_page() override { return *PcCodePage::find(1252); }
  std::optional<Bytes> read_shared(const std::string&, std::size_t) override { return std::nullopt; }
  bool write_shared(const std::string&, ByteView) override { return false; }

 private:
  test::TestEmulator& emulator_;
};

}  // namespace

int main() {
  test::TestEmulator emulator;
  auto& session = emulator.add(test::TestSession::make_3270('A'));
  session.show(full_screen(1920));
  ApiClient client(emulator, 1);
  std::printf("3270 session with 24x80 positions and 96 fields\n");
  measure("  make the picture of the screen", [&] { make_view(session); });
  const Bytes data = to_bytes(make_view(session));
  std::printf("  the picture has %zu bytes\n", data.size());
  measure("  write the picture as bytes", [&] { to_bytes(make_view(session)); });
  measure("  read the picture from bytes", [&] { from_bytes<ApiView>(data); });
  measure("  a complete request for the screen", [&] { client.look('A'); });
  measure("  a request for the data of a session", [&] { client.describe('A'); });
  measure("  a change of the session, without programs", [&] { emulator.service.changed(session, true); });
  client.watch('A', ApiWatch::Update, 0xff, true, {});
  measure("  a change of the session, with a program", [&] { emulator.service.changed(session, true); });
  BenchDde dde(emulator);
  const auto topic = make_dde_topic(dde, "SessionA", false);
  measure("  DDE: a request for the screen", [&] { topic->request("PS", kDdeText); });
  return 0;
}
