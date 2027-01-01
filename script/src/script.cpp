// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/script.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "openpcomm/ascii.h"

namespace openpcomm {

int ScriptCall::number(std::size_t index, int fallback) const {
  if (!has(index)) {
    return fallback;
  }
  const ScriptValue& value = arguments[index];
  if (const auto* whole = std::get_if<int>(&value)) {
    return *whole;
  }
  if (const auto* real = std::get_if<double>(&value)) {
    constexpr double kLimit = 2147483647.0;
    return std::isfinite(*real) ? static_cast<int>(std::lround(std::clamp(*real, -kLimit, kLimit))) : fallback;
  }
  if (const auto* logical = std::get_if<bool>(&value)) {
    return *logical ? 1 : 0;
  }
  int out = fallback;
  if (const auto* text = std::get_if<std::string>(&value)) {
    std::from_chars(text->data(), text->data() + text->size(), out);
  }
  return out;
}

std::string ScriptCall::text(std::size_t index) const {
  if (!has(index)) {
    return {};
  }
  const ScriptValue& value = arguments[index];
  if (const auto* text = std::get_if<std::string>(&value)) {
    return *text;
  }
  if (const auto* real = std::get_if<double>(&value); real != nullptr && *real != std::floor(*real)) {
    std::string out = std::to_string(*real);
    return out.substr(0, out.find_last_not_of('0') + 1);
  }
  return std::to_string(number(index));
}

std::optional<std::size_t> ScriptObject::find(std::string_view name) const {
  const auto all = members();
  const auto found = std::ranges::find_if(all, [name](const ScriptMember& item) { return ascii::same(item.name, name); });
  return found == all.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - all.begin()));
}

Script Script::read(const std::string& bytes) {
  const std::string text = Macro::text_of(bytes);
  Script out;
  bool in_header = false;
  int number = 0;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    std::string line = text.substr(start, end - start);
    line.erase(line.find_last_not_of(" \t\r") + 1);
    start = end + 1;
    ++number;
    const std::size_t equals = line.find('=');
    if (ascii::same(line, "[PCOMM SCRIPT HEADER]")) {
      in_header = true;
    } else if (ascii::same(line, "[PCOMM SCRIPT SOURCE]")) {
      out.source = text.substr(std::min(start, text.size()));
      out.first_line = number + 1;
      break;
    } else if (in_header && ascii::same(line.substr(0, equals), "LANGUAGE") && equals != std::string::npos) {
      out.language = line.substr(equals + 1);
      std::ranges::transform(out.language, out.language.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
    } else if (in_header && ascii::same(line.substr(0, equals), "DESCRIPTION") && equals != std::string::npos) {
      out.description = line.substr(equals + 1);
    }
  }
  return out;
}

std::string Script::line_of(const Action& action) const {
  const bool is_lua = language == "LUA";
  const auto* macro = std::get_if<RunMacro>(&action);
  const auto* typed = std::get_if<TypeText>(&action);
  std::string out = macro != nullptr ? "autECLMacro(\"" : "autECLSession.autECLPS.SendKeys(\"";
  for (const char c : macro != nullptr ? macro->name : typed != nullptr ? typed->text : action_text(action, false)) {
    if (const auto code = static_cast<unsigned char>(c); code < 0x20) {
      const std::string number = std::to_string(code);
      out += is_lua ? "\\" + std::string(3 - number.size(), '0') + number : "\" & Chr(" + number + ") & \"";
    } else if (c == '"' || (c == '\\' && is_lua)) {
      out += is_lua ? '\\' : '"';
      out += c;
    } else {
      out += c;
      // SendKeys uses this character for the names of keys.
      if (c == '[' && typed != nullptr) {
        out += c;
      }
    }
  }
  return out + "\")";
}

}  // namespace openpcomm
