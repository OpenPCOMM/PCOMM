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
  kBackground = 0x45,
  kField = 0xc0,
};

/// The highlight values.
enum Highlight : std::uint8_t { kBlink = 0xf1, kReverse = 0xf2, kUnderscore = 0xf4, kIntensify = 0xf8 };

/// The character set ID of the APL and line-drawing set.
inline constexpr std::uint8_t kAplSet = 0xf1;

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
