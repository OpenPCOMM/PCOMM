// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/window_views.h"

#include <algorithm>
#include <sstream>

#include "openpcomm/ascii.h"

namespace openpcomm {

namespace {

/// Return the name of the section for a view.
std::string section_of(std::size_t index) { return "View" + std::to_string(index + 1); }

/// Write a window: the place, how it shows, and its font. The name of the
/// font is the last part, because it can have spaces.
std::string state_text(const WindowState& state) {
  std::string out;
  for (const int value : state.place) {
    out += std::to_string(value) + " ";
  }
  return out + std::to_string(static_cast<int>(state.show)) + " " + (state.automatic_font ? "1 " : "0 ") +
         std::to_string(state.font_height) + " " + state.font;
}

/// Read a window.
/// @return False if the text is not correct.
bool read_state(const std::string& text, WindowState& out) {
  std::istringstream in(text);
  int show = 0, automatic = 0;
  for (int& value : out.place) {
    in >> value;
  }
  in >> show >> automatic >> out.font_height;
  if (!in || show < 0 || show > 2 || out.place[2] < 0 || out.place[3] < 0 || out.font_height < 4 || out.font_height > 200) {
    return false;
  }
  out.show = static_cast<WindowState::Show>(show);
  out.automatic_font = automatic != 0;
  std::getline(in >> std::ws, out.font);
  return true;
}

}  // namespace

WindowViews WindowViews::read(const IniFile& file) {
  WindowViews out;
  for (std::size_t i = 0; i < kMax; ++i) {
    WindowView view{file.get(section_of(i), "Name", ""), {}};
    if (view.name.empty()) {
      continue;
    }
    for (const auto& [key, value] : file.entries(section_of(i))) {
      // The case of a letter is important: sessions A to Z and a to z. The
      // keys of a file have no case, thus the key has the number.
      WindowState state;
      const int number = ascii::same(key.substr(0, 7), "Session") ? std::atoi(key.c_str() + 7) : 0;
      if (number >= 1 && number <= 52 && read_state(value, state)) {
        state.letter = static_cast<char>(number <= 26 ? 'A' + number - 1 : 'a' + number - 27);
        view.windows.push_back(std::move(state));
      }
    }
    out.set(std::move(view));
  }
  return out;
}

IniFile WindowViews::to_file() const {
  IniFile out;
  for (std::size_t i = 0; i < views_.size(); ++i) {
    out.set(section_of(i), "Name", views_[i].name);
    for (const WindowState& state : views_[i].windows) {
      const int number = state.letter >= 'a' ? state.letter - 'a' + 27 : state.letter - 'A' + 1;
      out.set(section_of(i), "Session" + std::to_string(number), state_text(state));
    }
  }
  return out;
}

const WindowView* WindowViews::find(std::string_view name) const {
  const auto found = std::ranges::find_if(views_, [name](const WindowView& view) { return ascii::same(view.name, name); });
  return found == views_.end() ? nullptr : &*found;
}

bool WindowViews::set(WindowView view) {
  if (const WindowView* old = find(view.name)) {
    views_[static_cast<std::size_t>(old - views_.data())] = std::move(view);
    return true;
  }
  if (views_.size() >= kMax) {
    return false;
  }
  views_.push_back(std::move(view));
  return true;
}

void WindowViews::remove(std::string_view name) {
  std::erase_if(views_, [name](const WindowView& view) { return ascii::same(view.name, name); });
}

}  // namespace openpcomm
