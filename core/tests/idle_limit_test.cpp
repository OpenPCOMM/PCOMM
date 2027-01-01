// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/idle_limit.h"

#include "test.h"

using namespace openpcomm;
using namespace std::chrono_literals;

TEST(idle_limit_ends_only_without_an_application) {
  const IdleLimit::Clock::time_point start{};
  OperatorInfo info;
  info.owner = OperatorInfo::Owner::ControlPoint;
  IdleLimit limit;
  CHECK(!limit.ended(info, false, start));
  CHECK(!limit.ended(info, false, start + 24h));  // There is no limit.

  limit.set(5min);
  CHECK(!limit.ended(info, true, start));
  CHECK(!limit.ended(info, false, start + 4min));
  info.column = 2;  // The user types.
  CHECK(!limit.ended(info, false, start + 5min));
  CHECK(!limit.ended(info, false, start + 9min));
  CHECK(limit.ended(info, false, start + 10min));
  CHECK(!limit.ended(info, false, start + 11min));

  info.owner = OperatorInfo::Owner::Application;
  CHECK(!limit.ended(info, false, start + 12min));
  CHECK(!limit.ended(info, false, start + 24h));
}
