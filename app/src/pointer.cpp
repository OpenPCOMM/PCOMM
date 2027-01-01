// SPDX-License-Identifier: AGPL-3.0-only
#include "pointer.h"

#include <shellapi.h>

#include <utility>

#include "keyboard_dialogs.h"
#include "macros.h"
#include "pointer_dialogs.h"
#include "text.h"

namespace openpcomm {

namespace {

/// Read a file with actions.
/// @tparam File   The class of the content.
/// @param name    The name in the settings. It can be empty.
/// @param usual   The content if there is no file.
/// @param profile, folder, error  The parameters of load_keypad().
template <typename File>
File load(const std::string& name, File usual, const Profile& profile, const CString& folder, CString& error) {
  if (name.empty()) {
    return usual;
  }
  const CString path = with_folder(to_window(name), folder);
  const auto text = read_file(path);
  if (const auto file = text ? File::read(IniFile(*text), keyboard_of(profile.type)) : std::nullopt) {
    return *file;
  }
  error = (text ? _T("A different program made the file ") : _T("The program cannot read the file ")) + path +
          _T(". The session uses the standard functions.");
  return usual;
}

}  // namespace

Keypad load_keypad(const Profile& profile, const CString& folder, CString& error) {
  return load(profile.pointer.keypad_file, Keypad::standard(keyboard_of(profile.type)), profile, folder, error);
}

MouseMap load_mouse(const Profile& profile, const CString& folder, CString& error) {
  return load(profile.pointer.mouse_file, MouseMap(), profile, folder, error);
}

PointerController::PointerController(CWnd& window, TerminalView& view, Profile& profile)
    : window_(window), view_(view), profile_(profile) {
  view_.set_click_handler([this](const MouseClick& event, int position) { return click(event, position); });
  keypad_.set_handlers([this](const Action& action) { view_.perform(action); },
                       [this](const Action& action) { show_text_(utf8_to_window(action_label(action)) + _T(".")); });
}

/// Show a problem with a file.
void PointerController::show_error(const CString& error) {
  if (!error.IsEmpty()) {
    window_.MessageBox(error, _T("OpenPCOMM"), MB_ICONEXCLAMATION);
  }
}

void PointerController::use_settings() {
  CString error;
  mouse_ = load_mouse(profile_, folder_(), error);
  macros_.clear();
  if (profile_.pointer.hotspots.macros) {
    for (const CString& name : MacroFolder(folder_()).names()) {
      macros_.push_back(window_to_utf8(name));
    }
  }
  if (profile_.pointer.hotspots.show) {
    view_.set_hotspots([this] { return shown_hotspots(); });
  } else {
    view_.set_hotspots({});
  }
  show_error(error);
}

// ---------------------------------------------------------------------------
// The clicks

/// Do the function of a click.
/// @return False if the click has no function here.
bool PointerController::click(const MouseClick& click, int position) {
  if (session_ == nullptr) {
    return false;
  }
  if (const Action* action = mouse_.find(click)) {
    // The action can change the map.
    const Action copy = *action;
    view_.perform(copy);
    return true;
  }
  if (click.button != MouseEvent::Button::Left || click.shift || click.control) {
    return false;
  }
  if (click_hotspot(click, position)) {
    return true;
  }
  const FieldScreen* fields = session_->fields();
  if (profile_.pointer.light_pen && !click.twice && fields != nullptr && position < fields->size() &&
      fields->can_select(position)) {
    view_.click(position);
    view_.press(Key::CursorSelect);
    return true;
  }
  return false;
}

/// Do the function of a hotspot. One that shows as a button needs one click,
/// and each other one needs a double click.
bool PointerController::click_hotspot(const MouseClick& click, int position) {
  const HotspotSettings& settings = profile_.pointer.hotspots;
  if (!click.twice && !settings.show) {
    return false;
  }
  const Screen& screen = session_->screen();
  const int row = position / screen.columns(), column = position % screen.columns();
  const KeyboardType type = keyboard_of(profile_.type);
  if (settings.show) {
    HotspotSettings buttons = settings;
    buttons.words = buttons.enter = false;
    if (const auto spot = HotspotFinder(buttons, type, macros_).find_at(screen, row, column)) {
      // The first click of a double click did the function.
      if (!click.twice) {
        do_hotspot(*spot, position);
      }
      return true;
    }
  }
  const auto spot = click.twice ? HotspotFinder(settings, type, macros_).find_at(screen, row, column) : std::nullopt;
  if (spot) {
    do_hotspot(*spot, position);
  }
  return spot.has_value();
}

void PointerController::do_hotspot(const Hotspot& spot, int position) {
  if (!spot.url.empty()) {
    // The finder gives only addresses with http and https.
    ShellExecute(window_.m_hWnd, _T("open"), utf8_to_window(spot.url), nullptr, nullptr, SW_SHOWNORMAL);
    return;
  }
  if (spot.moves_cursor) {
    view_.click(position);
  }
  view_.perform(spot.action);
}

/// Return the places that show as buttons.
std::vector<CellRun> PointerController::shown_hotspots() {
  std::vector<CellRun> out;
  if (session_ != nullptr) {
    for (const Hotspot& spot :
         HotspotFinder(profile_.pointer.hotspots, keyboard_of(profile_.type), macros_).find_all(session_->screen())) {
      out.push_back(spot.place);
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// The keypad and the dialogs

void PointerController::toggle_keypad() {
  if (keypad_.is_open()) {
    keypad_.DestroyWindow();
    return;
  }
  CString error;
  Keypad keypad = load_keypad(profile_, folder_(), error);
  show_error(error);
  CPoint place;
  GetCursorPos(&place);
  CRect window;
  window_.GetWindowRect(&window);
  // A key can also open the keypad.
  keypad_.open(window_, window.PtInRect(place) ? place : window.TopLeft() + CSize(80, 120), std::move(keypad));
}

void PointerController::keypad_setup() {
  if (KeypadSetupDialog(profile_, folder_(), &window_).DoModal() == IDOK && keypad_.is_open()) {
    CRect place;
    keypad_.GetWindowRect(&place);
    CString error;
    keypad_.open(window_, place.TopLeft(), load_keypad(profile_, folder_(), error));
  }
}

void PointerController::mouse_setup() {
  if (MouseSetupDialog(profile_, folder_(), &window_).DoModal() == IDOK) {
    use_settings();
  }
}

void PointerController::hotspots_setup() {
  if (HotspotsDialog(profile_, &window_).DoModal() == IDOK) {
    use_settings();
  }
}

}  // namespace openpcomm
