// SPDX-License-Identifier: AGPL-3.0-only
// The tables that tools/make-pc-codepages.py makes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace openpcomm::tables {

/// One single-byte code page for files on a PC.
struct PcCodePageData {
  int number;                  ///< The number, for example 850.
  std::uint16_t unicode[128];  ///< The characters X'80' to X'FF', or 0.
};

extern const PcCodePageData kPcCodePages[];
extern const std::size_t kPcCodePageCount;

}  // namespace openpcomm::tables
