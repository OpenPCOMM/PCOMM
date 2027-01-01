// SPDX-License-Identifier: AGPL-3.0-only
// The codes of the requests in SNA (GA27-3136, chapter 5).
#pragma once

#include <cstdint>

namespace openpcomm::sna::code {

inline constexpr std::uint8_t kUnitStatus = 0x04, kActivateLu = 0x0d, kDeactivateLu = 0x0e, kActivatePu = 0x11,
                              kDeactivatePu = 0x12, kBind = 0x31, kUnbind = 0x32, kCancel = 0x83, kChase = 0x84,
                              kStartTraffic = 0xa0, kClear = 0xa1, kShutdown = 0xc0, kShutdownComplete = 0xc1,
                              kBid = 0xc8, kSignal = 0xc9;

/// The headers of the network services. Each one has three bytes.
inline constexpr std::uint32_t kProcedureError = 0x010604, kTerminateSelf = 0x010683, kNotify = 0x810620;

}  // namespace openpcomm::sna::code
