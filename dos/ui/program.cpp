// SPDX-License-Identifier: AGPL-3.0-only
#include "program.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "cp437.h"
#include "dialog.h"
#include "files.h"
#include "key_map.h"
#include "openpcomm/utf8.h"
#include "openpcomm/version.h"

namespace openpcomm::dos {

namespace {

constexpr std::chrono::milliseconds kBlinkTime{500};
constexpr std::size_t kMessageWidth = 60;
constexpr const char* kExtension = ".WS";
constexpr ScreenSize kSizes[] = {{24, 80}, {32, 80}, {43, 80}, {27, 132}, {62, 160}};

/// The values of the session dialog. The fields change these objects.
struct SessionForm {
  Profile profile;
  int type = 0;
  std::string port;
  int size = 0;
  std::vector<ScreenSize> sizes;
  int code_page = 0;
  int cursor = 0;
};

/// Return the text of a number with a smallest number of digits.
std::string number_text(int number, int digits) {
  char out[16];
  std::snprintf(out, sizeof out, "%0*d", digits, number);
  return out;
}

/// Check the values of the session dialog and copy them to the profile.
/// @return The text of an error, or an empty text.
std::string read_form(SessionForm& form) {
  Profile& profile = form.profile;
  profile.type = form.type == 1 ? SessionType::Display5250 : SessionType::Display3270;
  profile.screen_size = form.sizes[form.size];
  profile.code_page = CodePage::numbers()[form.code_page];
  profile.appearance.cursor = static_cast<CursorShape>(form.cursor);
  int port = 0;
  for (const char digit : form.port) {
    if (digit < '0' || digit > '9' || (port = port * 10 + digit - '0') > 65535) {
      port = 0;
      break;
    }
  }
  if (profile.host.empty()) {
    return "Type the name or the address of the host.";
  }
  if (port == 0) {
    return "The port must be a number from 1 to 65535.";
  }
  if (profile.type == SessionType::Display5250 && std::ranges::count(Profile::sizes5250(), profile.screen_size) == 0) {
    return "A 5250 display has the size 24x80 or 27x132.";
  }
  profile.port = port;
  return {};
}

}  // namespace

Program::Program(Console& console, Environment environment)
    : console_(console), environment_(std::move(environment)) {
  console_.set_palette(painter_.palette());
}

// ---------------------------------------------------------------------------
// The main loop

void Program::start() {
  if (!slots_.empty() || !layers_.empty()) {
    return;
  }
  if (list_files(environment_.folder, kExtension).empty()) {
    new_session();
  } else {
    choose_profile();
  }
}

bool Program::step(Clock::time_point now) {
  bool worked = false;
  for (const auto& slot : slots_) {
    if (slot->connection->run(now)) {
      worked = true;
      changed_ = changed_ || slot.get() == current();
    }
    if (slot->connection->session().take_alarm()) {
      console_.alarm();
    }
  }
  while (const auto event = finished_ ? std::nullopt : console_.next_event()) {
    handle(*event);
    worked = changed_ = true;
  }
  if (now >= next_blink_) {
    next_blink_ = now + kBlinkTime;
    blink_shown_ = !blink_shown_;
    changed_ = changed_ || painter_.has_blink();
  }
  if (std::exchange(changed_, false) && !finished_) {
    draw();
  }
  return worked;
}

/// Draw the session and the layers, and show the result.
void Program::draw() {
  Surface& surface = console_.surface();
  std::optional<Cursor> cursor;
  if (const Slot* slot = current()) {
    select_mode();
    cursor = painter_.draw(surface, slot->connection->session(), slot->letter, status_text(*slot), blink_shown_);
  } else {
    surface.fill({0, 0, surface.rows(), surface.columns()}, {0xb0, style::kDesktop});
    surface.fill({surface.rows() - 1, 0, 1, surface.columns()}, {' ', style::kWindow});
    surface.text(surface.rows() - 1, 1, "OpenPCOMM   Press Alt for the menu.", style::kWindow);
  }
  for (const auto& layer : layers_) {
    cursor = layer->draw(surface);
  }
  console_.present(cursor);
}

/// Select the text mode for the screen and the OIA of the session.
void Program::select_mode() {
  const Screen& screen = current()->connection->session().screen();
  console_.select_size(screen.rows() + 1, screen.columns());
}

/// Show a different session.
void Program::show(int slot) {
  current_ = std::clamp(slot, 0, std::max(static_cast<int>(slots_.size()) - 1, 0));
  painter_.set_appearance(slots_.empty() ? Appearance{} : current()->profile.appearance);
  console_.set_palette(painter_.palette());
  changed_ = true;
}

/// Return the text for a connection that is not open, or an empty text.
std::string Program::status_text(const Slot& slot) const {
  const Connection& connection = *slot.connection;
  if (connection.state() == LinkState::Open) {
    return {};
  }
  if (!connection.error().empty()) {
    const std::string problem = environment_.network_problem();
    // The computer without a network needs a change by the user.
    return !problem.empty() ? problem : connection.error() + (connection.wanted() ? " Trying again." : "");
  }
  if (connection.state() == LinkState::Connecting) {
    return "Connecting to " + slot.profile.host + ", port " + std::to_string(slot.profile.port) + "...";
  }
  return "Not connected. Press Alt for the menu.";
}

void Program::push(std::unique_ptr<Layer> layer) {
  layers_.push_back(std::move(layer));
  changed_ = true;
}

void Program::message(const std::string& title, const std::string& text) {
  push(Dialog::message(title, wrap_text(text, kMessageWidth)));
}

// ---------------------------------------------------------------------------
// The events

void Program::handle(const Event& event) {
  if (layers_.empty()) {
    handle_session(event);
    return;
  }
  layers_.back()->handle(event);
  if (layers_.back()->done()) {
    const Layer::Action action = layers_.back()->take_action();
    layers_.pop_back();
    if (action) {
      action();
    }
  }
}

/// Use an event while no menu and no dialog is open.
void Program::handle_session(const Event& event) {
  Slot* slot = current();
  Session* session = slot == nullptr ? nullptr : &slot->connection->session();
  if (const auto* mouse = std::get_if<MouseInput>(&event)) {
    const auto position = session == nullptr ? std::nullopt : painter_.position(mouse->row, mouse->column);
    if (position) {
      session->mouse({mouse->button, mouse->action, mouse->shift, session->screen().shown(*position)});
    } else if (mouse->action != MouseEvent::Action::Release) {
      open_first_menu();
    }
    return;
  }
  if (const auto* tap = std::get_if<ModifierTap>(&event)) {
    if (*tap == ModifierTap::Alt) {
      open_first_menu();
    } else if (session != nullptr) {
      perform(*slot, slot->keyboard.find(chord_of(*tap == ModifierTap::RightControl)));
    }
    return;
  }
  const auto& press = std::get<KeyPress>(event);
  if (press.scan == scan::kControlTab && !slots_.empty()) {
    show((current_ + 1) % static_cast<int>(slots_.size()));
  } else if (slot != nullptr && perform(*slot, slot->keyboard.find(chord_of(press)))) {
    return;
  } else if (press.modifiers.alt && press.character == 0) {
    open_menu(MenuBar::letter_of(press));
  } else if (session != nullptr && press.is_text()) {
    session->type(from_cp437(press.character));
  }
}

/// Do the action of a key.
/// @param action  The action, or nullptr.
/// @return False if this program does not have the action.
bool Program::perform(Slot& slot, const Action* action) {
  Session& session = slot.connection->session();
  if (action == nullptr) {
    return false;
  }
  if (const auto* key = std::get_if<Key>(action)) {
    session.key(*key);
  } else if (const auto* typed = std::get_if<TypeText>(action)) {
    for (std::string_view text = typed->text; !text.empty();) {
      session.type(take_utf8(text));
    }
  } else if (*action == Action(Command::NextSession)) {
    show((current_ + 1) % static_cast<int>(slots_.size()));
  } else {
    return false;
  }
  return true;
}

/// Read the keyboard file of a session, or use its layout.
void Program::load_keyboard(Slot& slot) {
  const KeyboardSettings& settings = slot.profile.keyboard;
  const KeyboardType type = slot.connection->session().keyboard();
  const CodePage* const page = type == KeyboardType::KeyboardVt ? nullptr : CodePage::find(slot.profile.code_page);
  const bool bidi = page != nullptr && page->right_to_left();
  slot.keyboard = KeyboardMap(type, settings.layout, bidi);
  if (!settings.file.empty()) {
    // A file from a Windows computer has a directory that is not here. Then
    // look in the directory of the sessions.
    auto text = read_file(full_path(settings.file));
    if (!text) {
      text = read_file(full_path(settings.file.substr(settings.file.find_last_of("\\/:") + 1)));
    }
    if (text) {
      slot.keyboard = KeyboardMap::read(IniFile(*text), type, bidi);
    } else {
      message("Keyboard", "The program cannot read the keyboard file " + settings.file +
                              ". The session uses the standard layout.");
    }
  }
  add_dos_keys(slot.keyboard);
}

void Program::open_first_menu() { push(std::make_unique<MenuBar>(menus(), 0)); }

/// Open the menu with a hot key, if there is one.
void Program::open_menu(char key) {
  auto list = menus();
  if (const int menu = MenuBar::find(list, key); menu >= 0) {
    push(std::make_unique<MenuBar>(std::move(list), menu));
  }
}

/// Return the menus for the state of the program.
std::vector<Menu> Program::menus() {
  Slot* slot = current();
  const bool open = slot != nullptr;
  const bool wanted = open && slot->connection->wanted();
  const bool trace = open && slot->connection->session().trace().enabled();
  const bool space = slots_.size() < kMaxSessions;
  std::vector<Menu> out = {
      {"&Session",
       {{"&New...", [this] { new_session(); }, "", space},
        {"&Open...", [this] { choose_profile(); }, "", space},
        {"&Save", [this] { save(*current()); }, "", open},
        {"Save &as...", [this] { save_as(*current()); }, "", open},
        {"&Close", [this] { close_session(current_, nullptr); }, "", open},
        {},
        {"&Trace", [this] { change_trace(); }, "", open, trace},
        {},
        {"E&xit to DOS", [this] { exit(); }, ""}}},
      {"&Connection",
       {{"&Connect", [this] { connect(*current()); }, "", open && !wanted},
        {"&Disconnect", [this] { disconnect(*current()); }, "", wanted},
        {},
        {"&Settings...", [this] { configure(); }, "", open}}}};
  if (open) {
    Menu keys{"&Keys", {}};
    const KeyboardType keyboard = slot->connection->session().keyboard();
    for (const KeyName& name : key_names(keyboard)) {
      keys.items.push_back({name.label, [this, key = name.key] { current()->connection->session().key(key); },
                            shortcut(name.key, current()->keyboard)});
    }
    Menu windows{"&Window", {{"&Next session", [this] { show((current_ + 1) % static_cast<int>(slots_.size())); },
                              "Ctrl+Tab", slots_.size() > 1},
                             {}}};
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
      const Slot& item = *slots_[i];
      const std::string name = item.path.empty() ? item.profile.host : file_title(item.path);
      windows.items.push_back({std::string("&") + item.letter + "  " + name.substr(0, 40), [this, i] { show(i); }, "",
                               true, i == current_});
    }
    // A screen of 25 rows has space for 20 lines.
    if (windows.items.size() > 20) {
      windows.items.resize(20);
    }
    out.push_back(std::move(keys));
    out.push_back(std::move(windows));
  }
  out.push_back({"&Help",
                 {{"&Keyboard", [this] { show_keys(); }, "", open}, {"&About OpenPCOMM", [this] { show_about(); }, ""}}});
  return out;
}

// ---------------------------------------------------------------------------
// The sessions

std::string Program::full_path(const std::string& name) const {
  return environment_.folder == "." || name.find_first_of("\\/:") != std::string::npos
             ? name
             : environment_.folder + "/" + name;
}

void Program::open_profile(const std::string& path) {
  const auto content = read_file(path);
  if (!content) {
    message("Open", "The program cannot read the file " + path + ".");
    return;
  }
  IniFile file(*content);
  if (const std::string problem = Profile::problem(file, {.printer = false, .vt = false, .tls = false, .sna = false}); !problem.empty()) {
    message(file_title(path), problem);
    return;
  }
  Profile profile = Profile::read(file);
  add_session(path, std::move(file), std::move(profile));
}

/// Add a session and show it. Connect if the profile asks for it.
void Program::add_session(std::string path, IniFile file, Profile profile) {
  if (slots_.size() >= kMaxSessions) {
    message("Open", "The program has the largest number of sessions. Close a session first.");
    return;
  }
  auto slot = std::make_unique<Slot>();
  // Use the first letter that no session has.
  while (std::ranges::any_of(slots_, [&](const auto& other) { return other->letter == slot->letter; })) {
    ++slot->letter;
  }
  slot->path = std::move(path);
  slot->saved = Profile::read(file);
  slot->file = std::move(file);
  slot->profile = std::move(profile);
  make_connection(*slot);
  slots_.push_back(std::move(slot));
  show(static_cast<int>(slots_.size()) - 1);
  if (current()->profile.auto_connect && !current()->profile.host.empty()) {
    connect(*current());
  }
}

/// Make a new connection from the settings. The old one ends.
void Program::make_connection(Slot& slot) {
  // This screen has only text.
  Profile profile = slot.profile;
  profile.host_graphics = false;
  auto session = profile.make_session();
  session->set_keep_alive(slot.profile.keep_alive);
  slot.connection = std::make_unique<Connection>(environment_.make_link(slot.profile), std::move(session),
                                                 slot.profile.auto_reconnect);
  load_keyboard(slot);
}

void Program::connect(Slot& slot) {
  if (slot.profile.host.empty()) {
    configure();
    return;
  }
  if (!slot.profile.wants_password()) {
    slot.connection->connect();
    return;
  }
  // Without a password, the host shows its sign-on screen.
  auto password = std::make_shared<std::string>();
  const auto start = [&slot, password] {
    slot.connection->session().set_password(*password);
    slot.connection->connect();
    std::ranges::fill(*password, '\0');
  };
  auto dialog = std::make_unique<Dialog>("Sign on", std::vector<std::string>{"Host: " + slot.profile.host,
                                                                            "User: " + slot.profile.sign_on.user});
  dialog->add<TextField>("Password", *password, 20, true, 128);
  dialog->button("&OK", start).button("&Host screen", [password, start] {
    password->clear();
    start();
  });
  dialog->keep(password);
  push(std::move(dialog));
}

void Program::disconnect(Slot& slot) { slot.connection->disconnect(); }

/// Close a session. Ask first if it has changes.
/// @param slot  The number of the session.
/// @param next  The function to do after the session closed.
void Program::close_session(int slot, Layer::Action next) {
  const auto finish = [this, slot, next] {
    remove_session(slot);
    if (next) {
      next();
    }
  };
  Slot& item = *slots_[slot];
  if (item.profile == item.saved) {
    finish();
    return;
  }
  show(slot);
  auto dialog = std::make_unique<Dialog>(
      "Close", std::vector<std::string>{std::string("Session ") + item.letter + " has changes. Save them?"});
  dialog->button("&Save", [this, &item, finish] { save(item, finish); })
      .button("&Do not save", finish)
      .button("&Cancel");
  push(std::move(dialog));
}

void Program::remove_session(int slot) {
  slots_[slot]->connection->disconnect();
  slots_.erase(slots_.begin() + slot);
  show(current_ > slot ? current_ - 1 : current_);
}

// ---------------------------------------------------------------------------
// The commands of the menus

/// Show the dialog with the settings of a session.
/// @param profile  The first values.
/// @param title    The title of the dialog.
/// @param use      The function that gets the new settings.
void Program::edit_session(const Profile& profile, const std::string& title, std::function<void(Profile)> use) {
  auto form = std::make_shared<SessionForm>();
  form->profile = profile;
  form->type = profile.type == SessionType::Display5250 ? 1 : 0;
  form->port = std::to_string(profile.port);
  form->cursor = static_cast<int>(profile.appearance.cursor);
  form->sizes.assign(std::begin(kSizes), std::end(kSizes));
  if (std::ranges::count(form->sizes, profile.screen_size) == 0) {
    form->sizes.push_back(profile.screen_size);
  }
  form->size = static_cast<int>(std::ranges::find(form->sizes, profile.screen_size) - form->sizes.begin());
  std::vector<std::string> sizes, pages;
  for (const ScreenSize& size : form->sizes) {
    sizes.push_back(std::to_string(size.rows) + "x" + std::to_string(size.columns));
  }
  const std::vector<int> numbers = CodePage::numbers();
  for (const int number : numbers) {
    pages.push_back(number_text(number, 3));
  }
  form->code_page = std::max(static_cast<int>(std::ranges::find(numbers, profile.code_page) - numbers.begin()), 0) %
                    static_cast<int>(numbers.size());

  auto dialog = std::make_unique<Dialog>(title);
  Profile& values = form->profile;
  dialog->add<ChoiceField>("Type of display", form->type, std::vector<std::string>{"3270", "5250"})
      .add<TextField>("Host", values.host, 36)
      .add<TextField>("Port", form->port, 6, false, 5)
      .add<TextField>("LU or device names", values.lu_names, 36)
      .add<ChoiceField>("Screen size", form->size, sizes)
      .add<ChoiceField>("Host code page", form->code_page, pages)
      .add<TextField>("5250 sign-on user", values.sign_on.user, 12, false, 128)
      .add<ChoiceField>("Cursor", form->cursor, std::vector<std::string>{"Underline", "Half block", "Block"})
      .add<CheckField>("Use TN3270E", values.tn3270e)
      .add<CheckField>("Connect automatically", values.auto_connect)
      .add<CheckField>("Connect again after an error", values.auto_reconnect)
      .button("&OK", [form, use] { use(form->profile); }, [form] { return read_form(*form); })
      .button("&Cancel")
      .keep(form);
  push(std::move(dialog));
}

void Program::new_session() {
  edit_session(Profile{}, "New session", [this](Profile profile) { add_session("", IniFile{}, std::move(profile)); });
}

void Program::choose_profile() {
  const auto names = list_files(environment_.folder, kExtension);
  if (names.empty()) {
    message("Open", "This directory has no profiles (*.WS). Use New to make a session.");
    return;
  }
  auto lines = names;
  lines.emplace_back("(New session)");
  push(std::make_unique<ListWindow>("Open a session", lines, [this, names](int line) {
    if (line < static_cast<int>(names.size())) {
      open_profile(full_path(names[line]));
    } else {
      new_session();
    }
  }));
}

void Program::configure() {
  edit_session(current()->profile, "Session settings", [this](const Profile& profile) {
    Slot& slot = *current();
    Profile same_look = profile;
    same_look.appearance = slot.profile.appearance;
    const bool new_connection = !(same_look == slot.profile);
    const bool was_wanted = slot.connection->wanted();
    slot.profile = profile;
    if (new_connection) {
      make_connection(slot);
    }
    show(current_);
    if (new_connection && (was_wanted || profile.auto_connect)) {
      connect(slot);
    }
  });
}

/// Write the profile of a session.
/// @return False if there is an error. Then the user sees a message.
bool Program::write_profile(Slot& slot) {
  IniFile file = slot.file;
  slot.profile.write(file);
  if (!write_file(slot.path, file.text())) {
    message("Save", "The program cannot write the file " + slot.path + ".");
    return false;
  }
  slot.file = std::move(file);
  slot.saved = slot.profile;
  return true;
}

/// Save a session.
/// @param next  The function to do after the program wrote the file.
void Program::save(Slot& slot, Layer::Action next) {
  if (slot.path.empty()) {
    save_as(slot, std::move(next));
  } else if (write_profile(slot) && next) {
    next();
  }
}

/// Ask for a name and save a session.
void Program::save_as(Slot& slot, Layer::Action next) {
  auto name = std::make_shared<std::string>(slot.path.empty() ? "" : file_title(slot.path));
  const auto write = [this, &slot, name, next] {
    const std::string path = full_path(has_extension(*name, kExtension) ? *name : *name + kExtension);
    const auto use = [this, &slot, path, next] {
      const std::string old = std::exchange(slot.path, path);
      if (!write_profile(slot)) {
        slot.path = old;
      } else if (next) {
        next();
      }
    };
    if (path == slot.path || !read_file(path)) {
      use();
      return;
    }
    auto question = std::make_unique<Dialog>("Save", std::vector<std::string>{"The file exists. Replace it?"});
    question->button("&Cancel").button("&Replace", use);
    push(std::move(question));
  };
  auto dialog = std::make_unique<Dialog>("Save");
  dialog->add<TextField>("Name (8 characters)", *name, 30, false, 80)
      .button("&OK", write,
              [name] {
                const std::string title = file_title(*name);
                return title.empty() || title.size() > 8 || title.find_first_of(" .\"*+,/:;<=>?[\\]|") != std::string::npos
                           ? std::string("DOS cannot use this name.")
                           : std::string();
              })
      .button("&Cancel")
      .keep(name);
  push(std::move(dialog));
}

/// Start the trace, or stop it and write it to a file.
void Program::change_trace() {
  Slot& slot = *current();
  Trace& trace = slot.connection->session().trace();
  if (!trace.enabled()) {
    trace.enable(true);
    message("Trace", "The trace is on. Select Trace again to write it to a file. It can contain passwords.");
    return;
  }
  std::string text;
  const CodePage* page = CodePage::find(slot.profile.code_page);
  for (const TraceEntry& entry : trace.entries()) {
    text += Trace::format(entry, page) + "\r\n";
  }
  trace.enable(false);
  const std::string path = full_path(std::string("TRACE") + slot.letter + ".TXT");
  message("Trace", write_file(path, text) ? "The trace is in the file " + path + "."
                                          : "The program cannot write the file " + path + ".");
}

void Program::exit() {
  const auto connected = std::ranges::count_if(
      slots_, [](const auto& slot) { return slot->connection->state() == LinkState::Open; });
  if (connected == 0) {
    close_all();
    return;
  }
  auto dialog = std::make_unique<Dialog>(
      "Exit", std::vector<std::string>{"The exit ends the connections to the hosts."});
  dialog->button("&Exit", [this] { close_all(); }).button("&Cancel");
  push(std::move(dialog));
}

/// Close the sessions one after the other, then end the program.
void Program::close_all() {
  if (slots_.empty()) {
    finished_ = true;
  } else {
    close_session(0, [this] { close_all(); });
  }
}

void Program::show_keys() {
  const KeyboardType keyboard = current()->connection->session().keyboard();
  std::vector<std::string> lines;
  const auto add = [&lines](std::string key, const std::string& function) {
    key.resize(18, ' ');
    lines.push_back(key + function);
  };
  const auto add_key = [&](Key key, const std::string& function) {
    add(shortcut(key, current()->keyboard), function);
  };
  for (const KeyName& name : key_names(keyboard)) {
    std::string label = name.label;
    label.erase(std::ranges::find(label, '&'));
    add_key(name.key, label);
  }
  add("F1 to F12", "PF1 to PF12");
  add("Shift+F1 to F12", "PF13 to PF24");
  add_key(Key::NewLine, "New line");
  add_key(Key::Tab, "Next field");
  add_key(Key::BackTab, "Previous field");
  add_key(Key::Insert, "Insert mode");
  add("Alt", "Menu");
  add("Ctrl+Tab", "Next session");
  push(std::make_unique<ListWindow>("Keyboard", lines, nullptr));
}

void Program::show_about() {
  push(Dialog::message(
      "About OpenPCOMM",
      {std::string("OpenPCOMM for DOS, version ") + kVersion, "", "A terminal emulator for 3270 and 5250 hosts.",
       "License: AGPL-3.0-only. https://github.com/OpenPCOMM/PCOMM", "",
       "This product uses DOS/32 Advanced DOS Extender technology."}));
}

}  // namespace openpcomm::dos
