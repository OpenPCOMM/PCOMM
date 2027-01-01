// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/toolbar_layout.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>

namespace openpcomm {

namespace {

constexpr const char* kOwn = "OpenPCOMM";
constexpr const char* kCount = "ToolBarItems";
constexpr const char* kSection = "ToolBar";
/// The name of a button with an action. The values of the button follow.
constexpr const char* kAction = "Action";

/// The names of the parts, in the order of ToolbarPart.
constexpr std::string_view kNames[] = {"PrintScreen", "Copy",   "Paste", "Send", "Receive", "Display",   "Color", "Map",
                                       "Record",      "Stop",   "Play",  "Quit", "Clipboard", "Index", "Separator"};
static_assert(std::size(kNames) == kToolbarParts);

}  // namespace

std::string_view toolbar_part_name(ToolbarPart part) { return kNames[static_cast<std::size_t>(part)]; }

ToolbarLayout ToolbarLayout::standard() {
  using enum ToolbarPart;
  return {{PrintScreen, Separator, Copy, Paste, Separator, Send, Receive, Separator, Display, Color, Separator, Map,
           Separator, Record, Stop, Separator, Play, Quit, Separator, Clipboard, Separator, Index}};
}

std::optional<ToolbarLayout> ToolbarLayout::read(const IniFile& file, KeyboardType type) {
  const auto count = read_number(file.get(kOwn, kCount, ""));
  if (!count || *count < 0 || *count > kMaxItems) {
    return std::nullopt;
  }
  ToolbarLayout out;
  for (int i = 1; i <= *count; ++i) {
    const std::string name = file.get(kSection, "Item" + std::to_string(i), "");
    if (name == kAction) {
      out.items.emplace_back(ActionButton::read(file, kSection, i, type));
    } else if (const auto found = std::ranges::find(kNames, name); found != std::end(kNames)) {
      out.items.emplace_back(static_cast<ToolbarPart>(found - std::begin(kNames)));
    }
    // A newer version of the program can have more parts.
  }
  return out;
}

IniFile ToolbarLayout::to_file(KeyboardType type) const {
  IniFile out;
  out.set("Profile", "id", "BAR");
  out.set(kOwn, kCount, std::to_string(items.size()));
  for (std::size_t i = 0; i < items.size(); ++i) {
    const int number = static_cast<int>(i) + 1;
    const auto* button = std::get_if<ActionButton>(&items[i]);
    out.set(kSection, "Item" + std::to_string(number),
            button != nullptr ? kAction : std::string(toolbar_part_name(std::get<ToolbarPart>(items[i]))));
    if (button != nullptr) {
      button->write(out, kSection, number, type);
    }
  }
  return out;
}

}  // namespace openpcomm
