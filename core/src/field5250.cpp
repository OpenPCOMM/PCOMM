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

ShownField InputField5250::shown() const {
  constexpr int kFlag = 0x80, kDisplay = 0x40, kProtected = 0x20, kIntense = 0x10;
  const int type = static_cast<int>(shift());
  const bool hidden = (attribute & 0x07) == 0x07;
  const bool bright = (attribute & 0x02) != 0 && !hidden;
  const bool numeric = is_signed() || shift() == Shift5250::Numeric || shift() == Shift5250::NumericOnly ||
                       shift() == Shift5250::DigitsOnly;
  return {.field = {start, length, bypass(), numeric},
          .attribute = static_cast<std::uint8_t>(kFlag | (hidden ? 0 : kDisplay) | (bypass() ? kProtected : 0) |
                                                 (bright ? kIntense : 0) | type << 1 | (modified() ? 1 : 0)),
          .is_hidden = hidden,
          .is_intense = bright,
          .is_modified = modified(),
          .has_pen = pen()};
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
