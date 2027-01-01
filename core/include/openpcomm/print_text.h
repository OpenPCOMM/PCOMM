// SPDX-License-Identifier: AGPL-3.0-only
// The text that a VT host sends to the printer: it becomes jobs and pages.
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openpcomm {

/// Collects the text of a print job. The host does not always show the end of
/// a job, thus a job ends when no more text comes for a short time.
class PrintJob {
 public:
  using Clock = std::chrono::steady_clock;

  /// The time without text that ends a job.
  static constexpr std::chrono::seconds kQuietTime{3};
  /// The size that ends a job, in bytes. It limits the memory.
  static constexpr std::size_t kMaxSize = 4 << 20;

  /// Add text to the job.
  /// @param text  The text, in UTF-8.
  /// @param now   The time.
  void add(std::string_view text, Clock::time_point now);
  /// Return the job if it is complete, and start a new one.
  /// @param now  The time.
  std::optional<std::string> take(Clock::time_point now);
  /// Return the job also if more text can come. It can be empty.
  std::string take_all();

 private:
  std::string text_;
  Clock::time_point last_{};
};

/// Text for a printer as lines and pages. It uses CR, LF, FF, BS and HT, and
/// removes the other controls and the escape sequences.
class PrintText {
 public:
  using Page = std::vector<std::u32string>;

  /// @param text  The text, in UTF-8.
  explicit PrintText(std::string_view text);

  /// Return the number of characters in the longest line.
  int width() const;
  /// Return the pages. Lines that are too long continue on the next line.
  /// @param columns  The number of characters in one line of the paper.
  /// @param rows     The number of lines on the paper.
  std::vector<Page> pages(int columns, int rows) const;

 private:
  std::vector<Page> pages_;  ///< The pages of the host, without a limit.
};

}  // namespace openpcomm
