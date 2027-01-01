// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/random.h"

#include <cstdlib>
#include <random>

namespace openpcomm {

std::uint32_t random_number() {
#ifdef __APPLE__
  // The C++ library for Mac OS X 10.4 has no random_device.
  return arc4random();
#else
  return std::random_device{}();
#endif
}

}  // namespace openpcomm
