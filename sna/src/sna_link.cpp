// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_link.h"

namespace openpcomm::sna {

Bytes NodeIdentity::exchange_id(std::size_t maximum) const {
  const bool controller = type == NodeType::Type1;
  // A node of type 2 sends a fixed format. A 5250 controller sends its
  // length, the longest frame, and that it does not use segments.
  Bytes out = controller ? Bytes{0x11, 0x14} : Bytes{0x02, 0x00};
  append32(out, value());
  if (controller) {
    append(out, Bytes{0x00, 0x00, 0x00, 0x30});
    append16(out, static_cast<int>(maximum));
    out.resize(out[1]);
  }
  return out;
}

}  // namespace openpcomm::sna
