// SPDX-License-Identifier: AGPL-3.0-only
// The tables that tools/make-codepages.py makes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace openpcomm::tables {

/// One single-byte EBCDIC code page.
struct CodePageData {
  int number;                  ///< The number, for example 37.
  std::uint32_t charset;       ///< The character set ID and the code page ID.
  std::uint16_t unicode[256];  ///< The Unicode character of each byte, or 0.
};

extern const CodePageData kCodePages[];
extern const std::size_t kCodePageCount;

/// The Unicode characters of the APL and line-drawing set (code page 310).
extern const std::uint16_t kApl[256];

}  // namespace openpcomm::tables
