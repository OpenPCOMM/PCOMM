// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/mouse_map.h"

#include <utility>

namespace openpcomm {

namespace {

constexpr const char* kSection = "Mouse";
constexpr const char* kMark = "MouseFile";  // In the section [OpenPCOMM].

/// The name of a button in the file. The user sees it with the word button.
constexpr const char* kButtons[] = {"Left", "Right", "Middle"};

/// Return the key of a click in the file, for example C-Right2.
std::string key_of(const MouseClick& click) {
  return std::string(click.control ? "C-" : "") + (click.shift ? "S-" : "") + kButtons[static_cast<int>(click.button)] +
         (click.twice ? "2" : "");
}

}  // namespace

const std::vector<MouseClick>& MouseMap::clicks() {
  static const auto all = [] {
    std::vector<MouseClick> out;
    for (const auto button : {MouseEvent::Button::Left, MouseEvent::Button::Right, MouseEvent::Button::Middle}) {
      for (const bool twice : {false, true}) {
        for (const auto& [shift, control] : {std::pair(false, false), {true, false}, {false, true}, {true, true}}) {
          // The left button moves the cursor, and with Shift it marks a block.
          if (button != MouseEvent::Button::Left || twice || control) {
            out.push_back({button, twice, shift, control});
          }
        }
      }
    }
    return out;
  }();
  return all;
}

std::string MouseMap::name(const MouseClick& click) {
  return std::string(click.control ? "Ctrl+" : "") + (click.shift ? "Shift+" : "") +
         kButtons[static_cast<int>(click.button)] + (click.twice ? " double click" : " click");
}

std::optional<MouseMap> MouseMap::read(const IniFile& file, KeyboardType type) {
  if (!file.get("OpenPCOMM", kMark)) {
    return std::nullopt;
  }
  MouseMap out;
  for (const MouseClick& click : clicks()) {
    out.set(click, parse_action(file.get(kSection, key_of(click), "[none]"), type == KeyboardType::KeyboardVt));
  }
  return out;
}

IniFile MouseMap::to_file(KeyboardType type) const {
  IniFile out;
  out.set("Profile", "id", "MMP");
  out.set("OpenPCOMM", kMark, "1");
  for (const auto& [click, action] : actions_) {
    out.set(kSection, key_of(click), action_text(action, type == KeyboardType::KeyboardVt));
  }
  return out;
}

const Action* MouseMap::find(const MouseClick& click) const {
  const auto found = actions_.find(click);
  return found == actions_.end() ? nullptr : &found->second;
}

void MouseMap::set(const MouseClick& click, Action action) {
  if (std::holds_alternative<std::monostate>(action)) {
    actions_.erase(click);
  } else {
    actions_.insert_or_assign(click, std::move(action));
  }
}

}  // namespace openpcomm
