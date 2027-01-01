// SPDX-License-Identifier: AGPL-3.0-only
// The codes of the 5250 data stream.
#pragma once

#include <cstdint>

namespace openpcomm::ds5250 {

/// The commands. An escape character comes before each one.
inline constexpr std::uint8_t kEscape = 0x04;
namespace command {
inline constexpr std::uint8_t kSaveScreen = 0x02, kSavePartial = 0x03, kWriteToDisplay = 0x11, kRestoreScreen = 0x12,
                              kRestorePartial = 0x13, kCopyToPrinter = 0x16, kClearUnitAlternate = 0x20,
                              kWriteErrorCode = 0x21, kWriteErrorCodeWindow = 0x22, kRoll = 0x23, kClearUnit = 0x40,
                              kReadInput = 0x42, kClearFormat = 0x50, kReadModified = 0x52, kReadScreen = 0x62,
                              kReadScreenExtended = 0x64, kReadScreenPrint = 0x66, kReadScreenPrintExtended = 0x68,
                              kReadImmediate = 0x72, kReadModifiedAlternate = 0x82, kReadImmediateAlternate = 0x83,
                              kStructuredField = 0xf3, kSingleStructuredField = 0xf4;
}  // namespace command

/// The orders in a Write to Display command.
inline constexpr std::uint8_t kStartOfHeader = 0x01, kRepeatToAddress = 0x02, kEraseToAddress = 0x03,
                              kTransparentData = 0x10, kSetAddress = 0x11, kWriteExtended = 0x12, kInsertCursor = 0x13,
                              kMoveCursor = 0x14, kDisplayField = 0x15, kStartOfField = 0x1d;

/// Special characters.
inline constexpr std::uint8_t kDuplicate = 0x1c, kFieldMark = 0x1e, kBlank = 0x40, kMinus = 0x60, kZero = 0xf0,
                              kEndOfRow = 0xff;

/// The values of the extended attribute for two-byte characters.
inline constexpr std::uint8_t kDoubleByteStart = 0x81, kDoubleByteEnd = 0x80;

/// Attributes.
inline constexpr std::uint8_t kNormal = 0x20, kIntense = 0x22, kHidden = 0x27, kIntenseBlink = 0x2a,
                              kUnderlineSeparator = 0x34;

/// Return true if a code is an attribute.
constexpr bool is_attribute(std::uint8_t code) { return (code & 0xe0) == 0x20; }

/// The types of extended attributes.
inline constexpr std::uint8_t kScreenPlane = 0x00, kPrimaryPlane = 0x01, kColorPlane = 0x03, kIdeographicPlane = 0x05,
                              kAllPlanes = 0xff;

/// The codes that tell the host which key the user pressed.
namespace aid {
inline constexpr std::uint8_t kPf1 = 0x31, kPenAutoEnter = 0x3f, kForwardEdge = 0x50, kPa3 = 0x6b, kPa1 = 0x6c,
                              kPa2 = 0x6e, kFirstApplication = 0x70, kLastApplication = 0x7f, kMouseTwoEvents = 0x80,
                              kInboundField = 0x88, kPf13 = 0xb1, kClear = 0xbd, kRollLeft = 0xd9, kRollRight = 0xda,
                              kEnter = 0xf1, kHelp = 0xf3, kRollDown = 0xf4, kRollUp = 0xf5, kPrint = 0xf6,
                              kRecordBackspace = 0xf8;
}  // namespace aid

/// The answers to data with an error: the category, then the code.
namespace sense {
inline constexpr std::uint32_t kBadCommand = 0x10030101, kBadClearUnitAlternate = 0x10030105,
                               kBadOrder = 0x10050103, kBadFieldLength = 0x10050110, kBadFieldType = 0x10050111,
                               kBadFieldParameter = 0x10050112, kBadMinorLength = 0x10050113,
                               kBadMinorParameter = 0x10050114, kDataEnded = 0x10050121, kBadAddress = 0x10050122,
                               kAddressBefore = 0x10050123, kBadInputLength = 0x10050125, kBadInputAddress = 0x10050126,
                               kBadSavedScreen = 0x10050127, kFieldPastEnd = 0x10050128, kTableFull = 0x10050129,
                               kDataPastEnd = 0x1005012a, kBadHeaderLength = 0x1005012b, kBadRoll = 0x1005012c,
                               kBadExtendedType = 0x1005012d, kBadExtendedAttribute = 0x1005012f,
                               kBadAttribute = 0x10050130, kNoEscape = 0x10050131, kBadErrorWindow = 0x10050132,
                               kReadAfterSave = 0x10050134, kBadSegment = 0x10050135, kBadWordWrap = 0x10050136,
                               kScrollBarPastEnd = 0x10050138, kBadScrollBar = 0x10050139, kNoCursorChoice = 0x1005013a,
                               kChoicePastEnd = 0x1005013b, kTooManyChoices = 0x1005013c, kTwoDefaults = 0x1005013d,
                               kWriteOutsideField = 0x10050140, kWriteTooLong = 0x10050141,
                               kSelfCheckTooLong = 0x10050187, kBadSelfCheck = 0x10050188;
}  // namespace sense

}  // namespace openpcomm::ds5250
