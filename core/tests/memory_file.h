// SPDX-License-Identifier: AGPL-3.0-only
// A file in memory for the tests.
#pragma once

#include <algorithm>
#include <string>

#include "openpcomm/transfer.h"

namespace test {

class MemoryFile final : public openpcomm::TransferFile {
 public:
  /// @param text  The data for the reader.
  /// @param part  The largest number of bytes for one read.
  explicit MemoryFile(std::string text = {}, std::size_t part = 100000) : text_(std::move(text)), part_(part) {}

  std::optional<openpcomm::Bytes> read(std::size_t size) override {
    const auto count = std::min({size, part_, text_.size() - at_});
    openpcomm::Bytes out(text_.begin() + static_cast<std::ptrdiff_t>(at_),
                         text_.begin() + static_cast<std::ptrdiff_t>(at_ + count));
    at_ += count;
    return out;
  }
  bool write(openpcomm::ByteView data) override {
    text_.append(data.begin(), data.end());
    return true;
  }
  bool close(bool good) override {
    good_ = good;
    return true;
  }

  const std::string& text() const { return text_; }
  bool good() const { return good_; }

 private:
  std::string text_;
  std::size_t part_;
  std::size_t at_ = 0;
  bool good_ = false;
};

}  // namespace test
