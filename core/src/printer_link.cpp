// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_link.h"

namespace openpcomm {

std::optional<std::string> PrinterStart::update(const OperatorInfo& info) {
  // A host without TN3270E gives no name. Then a screen shows that the
  // connection is ready.
  const bool ready = !info.lu_name.empty() || info.owner == OperatorInfo::Owner::Application;
  if (!ready) {
    name_.reset();
    return std::nullopt;
  }
  if (name_ == info.lu_name) {
    return std::nullopt;
  }
  return name_ = info.lu_name;
}

}  // namespace openpcomm
