// SPDX-License-Identifier: AGPL-3.0-only
// Finds the Ctrl and Alt keys that have a function without other keys.
#pragma once

#include <optional>

#include "event.h"

namespace openpcomm::dos {

/// Finds the Ctrl and Alt keys that the user presses and releases alone.
/// The BIOS gives no key for them, only the state of each key.
class ModifierWatch {
 public:
  /// Use the new state of the keys.
  /// @param state  The keys that are down, as kLeftControl and the others.
  /// @return The key that the user released.
  std::optional<ModifierTap> update(unsigned state);
  /// Learn that the user pressed a different key at the same time.
  void cancel() { candidate_ = 0; }

  static constexpr unsigned kLeftControl = 1, kRightControl = 2, kAlt = 4, kOther = 8;

 private:
  unsigned last_ = 0;
  unsigned candidate_ = 0;
};

}  // namespace openpcomm::dos
