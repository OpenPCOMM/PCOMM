// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/keypad.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <utility>

namespace openpcomm {

namespace {

constexpr const char* kOwn = "OpenPCOMM";

/// Return the keys that follow each other.
Keypad::Pad keys(const char* prefix, Key first, int number, int count) {
  Keypad::Pad out;
  for (int i = 0; i < count; ++i) {
    out.push_back({prefix + std::to_string(number + i), static_cast<Key>(static_cast<int>(first) + i), {}});
  }
  return out;
}

/// Return two pads as one.
Keypad::Pad join(Keypad::Pad first, const Keypad::Pad& second) {
  first.insert(first.end(), second.begin(), second.end());
  return first;
}

}  // namespace

std::optional<int> read_number(const std::string& text, int base) {
  int out = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), out, base);
  return result.ec == std::errc{} && result.ptr == text.data() + text.size() ? std::optional(out) : std::nullopt;
}

std::string ActionButton::text() const {
  if (!label.empty() || std::holds_alternative<std::monostate>(action)) {
    return label;
  }
  if (const auto* typed = std::get_if<TypeText>(&action)) {
    return typed->text;
  }
  const auto* macro = std::get_if<RunMacro>(&action);
  return macro != nullptr ? macro->name : action_label(action);
}

ActionButton ActionButton::read(const IniFile& file, const std::string& section, int number, KeyboardType type) {
  const std::string key = std::to_string(number);
  ActionButton out;
  if (const auto text = file.get(section, "Button" + key)) {
    out.action = parse_action(*text, type == KeyboardType::KeyboardVt);
  }
  out.label = file.get(section, "Label" + key, "");
  if (const auto color = read_number(file.get(section, "Color" + key, ""), 16); color && *color >= 0 && *color <= 0xffffff) {
    out.color = static_cast<std::uint32_t>(*color);
  }
  return out;
}

void ActionButton::write(IniFile& file, const std::string& section, int number, KeyboardType type) const {
  const std::string key = std::to_string(number);
  if (!std::holds_alternative<std::monostate>(action)) {
    file.set(section, "Button" + key, action_text(action, type == KeyboardType::KeyboardVt));
  }
  if (!label.empty()) {
    file.set(section, "Label" + key, label);
  }
  if (color) {
    char text[16];
    std::snprintf(text, sizeof text, "%06X", static_cast<unsigned>(*color));
    file.set(section, "Color" + key, text);
  }
}

Keypad Keypad::standard(KeyboardType type) {
  Keypad out;
  const Pad edit = {{"Copy", Command::Copy, {}},        {"Paste", Command::Paste, {}},
                    {"Undo", Command::Undo, {}},        {"Print", Command::PrintScreen, {}},
                    {"Record", Command::RecordMacro, {}}, {"Play", Command::PlayMacro, {}}};
  if (type == KeyboardType::KeyboardVt) {
    out.pads = {join(keys("PF", Key::KeypadPf1, 1, 4), keys("F", Key::F6, 6, 8)),
                keys("F", Key::F14, 14, 7),
                Pad{{"Find", Key::Find, {}}, {"Insert", Key::Insert, {}}, {"Remove", Key::Delete, {}},
                    {"Select", Key::Select, {}}, {"Prev", Key::PreviousScreen, {}}, {"Next", Key::NextScreen, {}},
                    {"Escape", Key::Escape, {}}, {"Hold", Key::HoldScreen, {}}, {"Break", Key::Break, {}},
                    {"Help", Key::F15, {}}, {"Do", Key::F16, {}}, {"Enter", Key::KeypadEnter, {}}},
                edit};
  } else {
    const Pad moves = {{"Home", Key::Home, {}},       {"Tab", Key::Tab, {}},       {"Back Tab", Key::BackTab, {}},
                       {"New Line", Key::NewLine, {}}, {"Insert", Key::Insert, {}}, {"Delete", Key::Delete, {}}};
    out.pads = {keys("PF", Key::Pf1, 1, 12), keys("PF", Key::Pf13, 13, 12),
                type == KeyboardType::Keyboard5250
                    ? Pad{{"Enter", Key::Enter, {}}, {"Clear", Key::Clear, {}}, {"Reset", Key::Reset, {}},
                          {"Attn", Key::Attention, {}}, {"SysReq", Key::SysReq, {}}, {"Help", Key::Help, {}},
                          {"Field Exit", Key::FieldExit, {}}, {"Field +", Key::FieldPlus, {}},
                          {"Field -", Key::FieldMinus, {}}, {"Roll Up", Key::RollUp, {}},
                          {"Roll Down", Key::RollDown, {}}, {"Erase Input", Key::EraseInput, {}}}
                    : Pad{{"Enter", Key::Enter, {}}, {"Clear", Key::Clear, {}}, {"Reset", Key::Reset, {}},
                          {"PA1", Key::Pa1, {}}, {"PA2", Key::Pa2, {}}, {"PA3", Key::Pa3, {}},
                          {"Attn", Key::Attention, {}}, {"SysReq", Key::SysReq, {}}, {"Cursor Select", Key::CursorSelect, {}},
                          {"Erase EOF", Key::EraseEndOfField, {}}, {"Erase Input", Key::EraseInput, {}},
                          {"Dup", Key::Duplicate, {}}},
                join(moves, edit)};
  }
  for (Pad& pad : out.pads) {
    pad.resize(static_cast<std::size_t>(out.rows) * out.columns);
  }
  return out;
}

void Keypad::resize(int new_rows, int new_columns) {
  for (Pad& pad : pads) {
    Pad changed(static_cast<std::size_t>(new_rows) * new_columns);
    for (int row = 0; row < std::min(rows, new_rows); ++row) {
      for (int column = 0; column < std::min(columns, new_columns); ++column) {
        changed[static_cast<std::size_t>(row) * new_columns + column] =
            std::move(pad[static_cast<std::size_t>(row) * columns + column]);
      }
    }
    pad = std::move(changed);
  }
  rows = new_rows;
  columns = new_columns;
}

std::optional<Keypad> Keypad::read(const IniFile& file, KeyboardType type) {
  const auto rows = read_number(file.get(kOwn, "Rows", "")), columns = read_number(file.get(kOwn, "Columns", ""));
  if (!rows || !columns || *rows < 1 || *rows > kMaxRows || *columns < 1 || *columns > kMaxColumns) {
    return std::nullopt;
  }
  Keypad out;
  out.resize(*rows, *columns);
  for (int pad = 0; pad < kPads; ++pad) {
    const std::string section = "Pad" + std::to_string(pad + 1);
    for (std::size_t i = 0; i < out.pads[pad].size(); ++i) {
      out.pads[pad][i] = ActionButton::read(file, section, static_cast<int>(i) + 1, type);
    }
  }
  return out;
}

IniFile Keypad::to_file(KeyboardType type) const {
  IniFile out;
  out.set("Profile", "id", "PMP");
  out.set(kOwn, "Rows", std::to_string(rows));
  out.set(kOwn, "Columns", std::to_string(columns));
  for (int pad = 0; pad < kPads; ++pad) {
    const std::string section = "Pad" + std::to_string(pad + 1);
    for (std::size_t i = 0; i < pads[pad].size(); ++i) {
      pads[pad][i].write(out, section, static_cast<int>(i) + 1, type);
    }
  }
  return out;
}

}  // namespace openpcomm
