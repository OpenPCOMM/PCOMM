// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/stream_transfer.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr std::uint8_t kStart[] = {'*', '*', 0x18, 'B', '0'};
// The host repeats its first message. More data than this is not a start.
constexpr std::size_t kMaxData = 64 * 1024;

}  // namespace

void ZmodemDetector::examine(Bytes& text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    const std::uint8_t byte = text[i];
    if (matched_ == std::size(kStart)) {
      matched_ = 0;
      if (byte == '0' || byte == '1') {
        request_ = byte == '0' ? Request::HostSends : Request::HostReceives;
        data_.assign(std::begin(kStart), std::end(kStart));
        data_.insert(data_.end(), text.begin() + static_cast<std::ptrdiff_t>(i), text.end());
        // The start of the message can be in an older part of the text.
        text.resize(i - std::min(i, std::size(kStart)));
        return;
      }
    }
    if (byte == kStart[matched_]) {
      ++matched_;
    } else if (!(byte == '*' && matched_ == 2)) {  // Three asterisks also end with two.
      matched_ = byte == '*' ? 1 : 0;
    }
  }
}

void ZmodemDetector::add(ByteView data) { append(data_, data.first(std::min(data.size(), kMaxData - std::min(kMaxData, data_.size())))); }

Bytes ZmodemDetector::take() {
  request_ = Request::None;
  matched_ = 0;
  return std::exchange(data_, {});
}

}  // namespace openpcomm
