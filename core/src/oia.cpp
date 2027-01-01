// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/oia.h"

#include <algorithm>

namespace openpcomm {

namespace {

/// Return the OIA text for a locked keyboard.
const char* inhibit_text(Inhibit inhibit) {
  switch (inhibit) {
    case Inhibit::None: return "";
    case Inhibit::NotConnected: return "X  Not connected";
    case Inhibit::Wait: return "X  Wait";
    case Inhibit::System: return "X  System";
    case Inhibit::ProtectedField: return "X  Protected field";
    case Inhibit::NumericOnly: return "X  Numbers only";
    case Inhibit::FieldFull: return "X  Field is full";
    case Inhibit::WrongSet: return "X  Not for this field";
    case Inhibit::NotSupported: return "X  No function";
    case Inhibit::Hold: return "X  Hold";
    case Inhibit::OperatorError: return "X  Error ";
  }
  return "";
}

}  // namespace

std::string oia_text(const OperatorInfo& info, KeyboardType keyboard) {
  std::string out;
  switch (info.owner) {
    case OperatorInfo::Owner::None: out = "  "; break;
    case OperatorInfo::Owner::Text: out = "N "; break;
    case OperatorInfo::Owner::Application: out = info.enhanced ? "EA" : "TA"; break;
    case OperatorInfo::Owner::ControlPoint: out = "ES"; break;
  }
  out += "     ";
  out += inhibit_text(info.inhibit);
  if (info.inhibit == Inhibit::OperatorError && info.error_code != 0) {
    out += std::to_string(info.error_code);
  }
  out.resize(std::max<std::size_t>(out.size() + 2, 32), ' ');
  out += info.insert ? "Insert  " : "        ";
  if (keyboard == KeyboardType::Keyboard5250) {
    out += info.message_waiting ? "Message  " : "         ";
    out += info.system_request ? "SysReq  " : "        ";
  }
  if (info.editing) {
    out += "Edit  ";
  }
  if (info.compose) {
    out += "Compose  ";
  }
  if (info.scrolled != 0) {
    out += "History " + std::to_string(info.scrolled) + "  ";
  }
  return out + info.lu_name;
}

}  // namespace openpcomm
