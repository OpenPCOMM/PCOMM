// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/field5250.h"

#include <algorithm>

#include "openpcomm/archive.h"

namespace openpcomm {

std::optional<std::uint8_t> InputField5250::control_word(std::uint8_t type) const {
  const auto found = std::ranges::find(controls, type, [](std::uint16_t word) { return word >> 8; });
  if (found == controls.end()) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(*found);
}

Segment5250 InputField5250::segment() const {
  // Word wrap uses the same type of control word. Look for the other one.
  for (const std::uint16_t word : controls) {
    if (word >> 8 == fcw::kContinued && (word & 0xff) != fcw::kWordWrap) {
      return static_cast<Segment5250>(word & 3);
    }
  }
  return Segment5250::None;
}

bool InputField5250::word_wrap() const {
  return std::ranges::find(controls, fcw::kContinued << 8 | fcw::kWordWrap) != controls.end();
}

bool InputField5250::pen() const {
  const auto type = control_word(fcw::kPen);
  return type && (*type == 2 || *type == 3 || *type == 6);
}

void InputField5250::archive(Archive& archive, const ScreenSize& size) {
  archive.value(start);
  archive.value(length);
  archive.value(format);
  archive.value(attribute);
  archive.list(controls);
  auto type = control ? control->type() : Control5250::Type::None;
  archive.value(type);
  if (archive.loading()) {
    control = Control5250::make(type);
  }
  if (control) {
    control->archive(archive, size);
  }
}

}  // namespace openpcomm
