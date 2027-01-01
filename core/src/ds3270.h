// SPDX-License-Identifier: AGPL-3.0-only
// The codes of the 3270 data stream (GA23-0059).
#pragma once

#include <cstdint>

namespace openpcomm::ds3270 {

/// The orders in the data of a Write command.
enum Order : std::uint8_t {
  kNull = 0x00,
  kProgramTab = 0x05,
  kGraphicEscape = 0x08,
  kFormFeed = 0x0c,
  kCarriageReturn = 0x0d,
  kSetBufferAddress = 0x11,
  kEraseUnprotected = 0x12,
  kInsertCursor = 0x13,
  kNewLine = 0x15,
  kEndOfMedium = 0x19,
  kDuplicate = 0x1c,
  kStartField = 0x1d,
  kFieldMark = 0x1e,
  kSetAttribute = 0x28,
  kStartFieldExtended = 0x29,
  kModifyField = 0x2c,
  kRepeatToAddress = 0x3c,
  kSubstitute = 0x3f,
  kEightOnes = 0xff,
};

/// The types of extended attributes.
enum AttributeType : std::uint8_t {
  kResetAll = 0x00,
  kHighlight = 0x41,
  kForeground = 0x42,
  kCharacterSet = 0x43,
  kInputControl = 0xfe,  // It permits the user to add Shift Out and Shift In.
  kBackground = 0x45,
  kTransparency = 0x46,  ///< Shows or hides the graphics behind a character.
  kField = 0xc0,
};

/// The highlight values.
enum Highlight : std::uint8_t { kBlink = 0xf1, kReverse = 0xf2, kUnderscore = 0xf4, kIntensify = 0xf8 };

/// The character set ID of the APL and line-drawing set.
inline constexpr std::uint8_t kAplSet = 0xf1;
/// The character set for the two-byte characters.
inline constexpr std::uint8_t kDoubleByteSet = 0xf8;

/// The value of kTransparency that hides the graphics.
inline constexpr std::uint8_t kOpaque = 0xff;
/// The color that shows the three planes of a symbol.
inline constexpr std::uint8_t kNeutralColor = 0xf7;

/// The attention identifiers that are not one key.
enum Aid : std::uint8_t {
  kNoAid = 0x60,
  kStructuredField = 0x88,
  kReadPartition = 0x61,
  kEnter = 0x7d,
  kSelectorPen = 0x7e,
  kClear = 0x6d,
  kTestRequest = 0xf0,
};

/// The bits of the Write Control Character.
enum WriteControl : std::uint8_t {
  kReset = 0x40,
  kStartPrinter = 0x08,
  kSoundAlarm = 0x04,
  kRestoreKeyboard = 0x02,
  kResetModified = 0x01,
};

/// The commands, with the codes that SNA hosts use.
enum Command : std::uint8_t {
  kWrite = 0xf1,
  kEraseWrite = 0xf5,
  kEraseWriteAlternate = 0x7e,
  kReadBuffer = 0xf2,
  kReadModified = 0xf6,
  kReadModifiedAll = 0x6e,
  kEraseAllUnprotected = 0x6f,
  kWriteStructuredField = 0xf3,
  kNoOperation = 0x03,
  kUnknown = 0x00,
};

/// Change a channel command code to the SNA code of the same command.
constexpr std::uint8_t normalize(std::uint8_t command) {
  switch (command) {
    case 0x01: return kWrite;
    case 0x05: return kEraseWrite;
    case 0x0d: return kEraseWriteAlternate;
    case 0x02: return kReadBuffer;
    case 0x06: return kReadModified;
    case 0x0e: return kReadModifiedAll;
    case 0x0f: return kEraseAllUnprotected;
    case 0x11: return kWriteStructuredField;
    case kWrite:
    case kEraseWrite:
    case kEraseWriteAlternate:
    case kReadBuffer:
    case kReadModified:
    case kReadModifiedAll:
    case kEraseAllUnprotected:
    case kWriteStructuredField:
    case kNoOperation: return command;
    default: return kUnknown;
  }
}

/// The structured fields from the host.
enum StructuredFieldId : std::uint8_t {
  kResetPartition = 0x00,
  kReadPartitionField = 0x01,
  kEraseReset = 0x03,
  kLoadSymbols = 0x06,
  kSetReplyMode = 0x09,
  kSetWindowOrigin = 0x0b,
  kCreatePartition = 0x0c,
  kDestroyPartition = 0x0d,
  kActivatePartition = 0x0e,
  kOutbound3270 = 0x40,
  kScsData = 0x41,
  kDataTransfer = 0xd0,
  kLongId = 0x0f,       ///< The ID has two bytes.
  kBeginEndOfFile = 0x85,  ///< The second byte of the ID.
};

/// The types of query replies.
enum QueryCode : std::uint8_t {
  kSummary = 0x80,
  kUsableArea = 0x81,
  kAlphanumericPartitions = 0x84,
  kCharacterSets = 0x85,
  kDoubleByteAsia = 0x91,
  kColor = 0x86,
  kHighlighting = 0x87,
  kReplyModes = 0x88,
  kDataManagement = 0x95,  ///< The transfer of files.
  kFileLimits = 0x9f,
  kDeviceCharacteristics = 0xa0,
  kImplicitPartition = 0xa6,
  kTransparencyValues = 0xa8,
  kSegment = 0xb0,
  kProcedure = 0xb1,
  kLineTypes = 0xb2,
  kPort = 0xb3,
  kGraphicColor = 0xb4,
  kGraphicSymbolSets = 0xb6,
  kNullReply = 0xff,
};

/// Return the byte for a 6-bit value in the data stream.
/// Each result is a character that all host connections can carry.
/// @param value  A number from 0 to 63.
constexpr std::uint8_t encode6(int value) {
  value &= 0x3f;
  const int low = value & 0x0f;
  if (value == 0) {
    return 0x40;
  }
  // The code is the character of a printable EBCDIC byte with these 6 bits.
  if (low >= 1 && low <= 9) {
    return static_cast<std::uint8_t>(value == 0x21 ? 0x61 : 0xc0 | value);
  }
  if (value == 0x30) {
    return 0xf0;
  }
  return static_cast<std::uint8_t>(0x40 | value);
}

}  // namespace openpcomm::ds3270
