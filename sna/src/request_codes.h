// SPDX-License-Identifier: AGPL-3.0-only
// The codes of the requests in SNA (GA27-3136, chapter 5).
#pragma once

#include <cstdint>

namespace openpcomm::sna::code {

inline constexpr std::uint8_t kUnitStatus = 0x04, kActivateLu = 0x0d, kDeactivateLu = 0x0e, kActivatePu = 0x11,
                              kDeactivatePu = 0x12, kBind = 0x31, kUnbind = 0x32, kCancel = 0x83, kChase = 0x84,
                              kStartTraffic = 0xa0, kClear = 0xa1, kShutdown = 0xc0, kShutdownComplete = 0xc1,
                              kRequestShutdown = 0xc2, kBid = 0xc8, kSignal = 0xc9, kStopBrackets = 0x70,
                              kReadyToReceive = 0x05;

/// The status of a unit in LUSTAT.
inline constexpr std::uint32_t kAvailable = 0x00010000, kPrinterCannotSend = 0x00020000, kNoOperation = 0x00060000,
                               kUnavailable = 0x08310000;

/// The types of an UNBIND.
inline constexpr std::uint8_t kBindFollows = 0x02, kLinkLost = 0x08, kControlPointGone = 0x0a;

/// The headers of the network services. Each one has three bytes.
inline constexpr std::uint32_t kProcedureError = 0x010604, kTerminateSelf = 0x010683, kRequestTest = 0x010380, kNotify = 0x810620;

}  // namespace openpcomm::sna::code
