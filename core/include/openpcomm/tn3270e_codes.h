// SPDX-License-Identifier: AGPL-3.0-only
// The codes of TN3270E (RFC 2355). The two sides of a connection use them.
#pragma once

#include <cstddef>
#include <cstdint>

namespace openpcomm::tn3270e {

/// The codes in the subnegotiation (section 7).
inline constexpr std::uint8_t kAssociate = 0, kConnect = 1, kDeviceType = 2, kFunctions = 3, kIs = 4, kReason = 5,
                              kReject = 6, kRequest = 7, kSend = 8;

/// The data types in the header (section 8.1).
inline constexpr std::uint8_t kData3270 = 0, kDataScs = 1, kResponse = 2, kBindImage = 3, kUnbind = 4, kDataNvt = 5,
                              kDataSscp = 7, kPrintEndOfJob = 8, kBid = 9;

inline constexpr std::size_t kHeaderSize = 5;
inline constexpr std::uint8_t kErrorResponse = 1, kAlwaysResponse = 2;
inline constexpr std::uint8_t kSendData = 1;  ///< The request flag of contention resolution.
inline constexpr std::uint8_t kPositive = 0, kNegative = 1;

/// The causes of a negative response (section 10.4.2).
inline constexpr std::uint8_t kCommandReject = 0, kInterventionRequired = 1, kOperationCheck = 2, kComponentDisconnected = 3;

}  // namespace openpcomm::tn3270e
