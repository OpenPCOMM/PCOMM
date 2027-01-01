// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the requests to servers of the host. The codes are from the
// public manual of the emulator programming interfaces.
#include "api_host.h"
#include "openpcomm/srpi.h"

using namespace openpcomm;

TEST(srpi_route) {
  test::TestEmulator emulator;
  ApiClient client(emulator, 1);
  CHECK_EQ(route_srpi(client, "SERVER  "), 0x01000410u);
  auto& session = emulator.add(test::TestSession::make_3270('A'));
  CHECK_EQ(route_srpi(client, "SERVER  "), 0x01000402u);
  CHECK_EQ(route_srpi(client, "a$#@9ZZZ"), 0x01000402u);
  for (const char* const name : {"        ", " SERVER ", "SER VER ", "SERVER", "SERVER! "}) {
    CHECK_EQ(route_srpi(client, name), 0x01000608u);
  }
  session.permit(false);
  CHECK_EQ(route_srpi(client, "SERVER  "), 0x01000410u);
}
