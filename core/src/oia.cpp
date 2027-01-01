// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/oia.h"

#include <algorithm>

namespace openpcomm {

namespace {

/// Return the OIA text for a locked keyboard.
const char* inhibit_text(Inhibit inhibit) {
  switch (inhibit) {
    case Inhibit::None: return "";
    case Inhibit::NotConnected: return "Not connected";
    case Inhibit::Wait: return "Wait";
    case Inhibit::System: return "System";
    case Inhibit::ProtectedField: return "Protected field";
    case Inhibit::NumericOnly: return "Numbers only";
    case Inhibit::FieldFull: return "Field is full";
    case Inhibit::WrongSet: return "Not for this field";
    case Inhibit::NotSupported: return "No function";
    case Inhibit::Hold: return "Hold";
    case Inhibit::OperatorError: return "Error";
  }
  return "";
}

/// Return the number of columns of a text. The characters from U+3000, for
/// example the Japanese ones, use two columns.
/// @param text  The text in UTF-8.
std::size_t columns(const std::string& text) {
  std::size_t out = 0;
  for (const char byte : text) {
    const auto value = static_cast<unsigned char>(byte);
    out += value >= 0xe3 && value < 0xf0 ? 2 : (value & 0xc0) != 0x80 ? 1 : 0;
  }
  return out;
}

}  // namespace

std::string oia_text(const OperatorInfo& info, KeyboardType keyboard, const Translation& language) {
  std::string out;
  // Put a word, and spaces to the position where the next one starts. The
  // positions stay the same while the keyboard has the same state.
  const auto put = [&out, &language](const std::string& word, bool shown) {
    const std::string text = language.find(word);
    out += shown ? text + "  " : std::string(columns(text) + 2, ' ');
  };
  switch (info.owner) {
    case OperatorInfo::Owner::None: out = "  "; break;
    case OperatorInfo::Owner::Text: out = "N "; break;
    case OperatorInfo::Owner::Application: out = info.enhanced ? "EA" : "TA"; break;
    case OperatorInfo::Owner::ControlPoint: out = "ES"; break;
  }
  out += "     ";
  if (const std::string_view cause = inhibit_text(info.inhibit); !cause.empty()) {
    out += "X  " + language.find(std::string(cause));
    if (info.inhibit == Inhibit::OperatorError && info.error_code != 0) {
      out += " " + std::to_string(info.error_code);
    }
  }
  out.append(std::max<std::size_t>(columns(out) + 2, 32) - columns(out), ' ');
  put("Insert", info.insert);
  if (keyboard == KeyboardType::Keyboard5250) {
    put("Message", info.message_waiting);
    put("SysReq", info.system_request);
  }
  if (info.editing) {
    put("Edit", true);
  }
  if (info.compose) {
    put("Compose", true);
  }
  if (info.scrolled != 0) {
    out += language.find("History") + " " + std::to_string(info.scrolled) + "  ";
  }
  return out + info.lu_name;
}

}  // namespace openpcomm
