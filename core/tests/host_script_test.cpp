// SPDX-License-Identifier: AGPL-3.0-only
// Plays all host scripts of the directory data/hosts.
#include "host_script.h"

#include <filesystem>

#include "test.h"

using test::HostScript;

TEST(host_scripts) {
  int count = 0;
  for (const auto& entry : std::filesystem::directory_iterator(OPENPCOMM_TEST_DATA "/hosts")) {
    const HostScript script = HostScript::load(entry.path().string());
    CHECK(!script.steps.empty());
    script.play(false);
    script.play(true);
    ++count;
  }
  CHECK(count >= 20);
}
