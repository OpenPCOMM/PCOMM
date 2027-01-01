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
/// The code pages that come from ICU.
extern const CodePageData kIcuCodePages[];
extern const std::size_t kIcuCodePageCount;

/// The two-byte characters of one EBCDIC code page.
struct DoubleByteData {
  int number;                      ///< The number of the code page, for example 939.
  std::uint32_t charset;           ///< The character set ID and the code page ID.
  const char16_t (*rows)[193];     ///< The characters for the second bytes X'40' to X'FF', or 0.
  const std::uint16_t* places;     ///< The row for each first byte from X'40'.
  const std::uint16_t (*extras)[2];  ///< Unicode characters that have a code of their own.
  std::size_t extra_count;
};

extern const DoubleByteData kDoubleByte[];
extern const std::size_t kDoubleByteCount;

/// The Unicode characters of the APL and line-drawing set (code page 310).
extern const std::uint16_t kApl[256];

}  // namespace openpcomm::tables
