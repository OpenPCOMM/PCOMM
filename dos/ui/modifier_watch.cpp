// SPDX-License-Identifier: AGPL-3.0-only
#include "modifier_watch.h"

#include <bit>
#include <utility>

namespace openpcomm::dos {

std::optional<ModifierTap> ModifierWatch::update(unsigned state) {
  const unsigned before = std::exchange(last_, state);
  if (state == before) {
    return std::nullopt;
  }
  if (before == 0 && std::has_single_bit(state) && state != kOther) {
    candidate_ = state;
    return std::nullopt;
  }
  const unsigned released = std::exchange(candidate_, 0);
  if (released == 0 || state != 0) {
    return std::nullopt;
  }
  return released == kLeftControl ? ModifierTap::LeftControl
                                  : released == kRightControl ? ModifierTap::RightControl : ModifierTap::Alt;
}

}  // namespace openpcomm::dos
