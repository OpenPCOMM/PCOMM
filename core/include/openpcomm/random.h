// SPDX-License-Identifier: AGPL-3.0-only
// Random numbers that other programs cannot calculate.
#pragma once

#include <cstdint>

namespace openpcomm {

/// Return a random number from the operating system.
std::uint32_t random_number();

}  // namespace openpcomm
