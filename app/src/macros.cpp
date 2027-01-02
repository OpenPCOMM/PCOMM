// SPDX-License-Identifier: AGPL-3.0-only
#include "macros.h"

#include <shellapi.h>

#include <algorithm>
#include <utility>

#include "app.h"
#include "language.h"
#include "macro_dialogs.h"
#include "policies.h"
#include "text.h"

namespace openpcomm {

namespace {

constexpr const TCHAR* kTitle = N_("Macro");
constexpr const TCHAR* kExtension = _T(".mac");

}  // namespace

// ---------------------------------------------------------------------------
// MacroFolder

std::vector<CString> MacroFolder::names() const {
  std::vector<CString> out;
  WIN32_FIND_DATA data;
  const HANDLE search = FindFirstFile(path_ + kPathSeparator + _T("*") + kExtension, &data);
  if (search == INVALID_HANDLE_VALUE) {
    return out;
  }
  do {
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      out.push_back(file_title(data.cFileName));
    }
  } while (FindNextFile(search, &data));
  FindClose(search);
  std::ranges::sort(out, [](const CString& a, const CString& b) { return a.CompareNoCase(b) < 0; });
  return out;
}

CString MacroFolder::path_of(const CString& name) const {
  const bool has_extension = name.Right(4).CompareNoCase(kExtension) == 0;
  return with_folder(has_extension ? name : name + kExtension, path_);
}

// ---------------------------------------------------------------------------
// MacroController

void MacroController::set_session(Session* session) {
  player_.stop();
  script_.finish();
  recorder_.reset();
  session_ = session;
}

/// Give the input to the recorder, but not the input of a macro. Then tell
/// the window about the new state.
void MacroController::update() {
  if (session_ != nullptr) {
    session_->set_listener(recorder_ && !playing() ? &*recorder_ : nullptr);
  }
  on_change_();
}

bool MacroController::can(MacroCommand command) const {
  switch (command) {
    case MacroCommand::Record: return session_ != nullptr && !recorder_ && !playing();
    case MacroCommand::Pause:
    case MacroCommand::Stop:
    case MacroCommand::Cancel: return recorder_.has_value();
    case MacroCommand::Play: return session_ != nullptr && !playing();
    case MacroCommand::Quit: return playing();
    case MacroCommand::Setup: return true;
  }
  return false;
}

void MacroController::perform(MacroCommand command) {
  if (!can(command)) {
    return;
  }
  switch (command) {
    case MacroCommand::Record: start_record(); break;
    case MacroCommand::Pause: recorder_->pause(!recorder_->paused(), *session_); break;
    case MacroCommand::Stop: save_record(); break;
    case MacroCommand::Cancel: recorder_.reset(); break;
    case MacroCommand::Play:
      if (PlayMacroDialog dialog(folder(), &window_); dialog.DoModal() == IDOK) {
        const std::string name = from_window(dialog.name());
        record(RunMacro{name});
        play(name);
      }
      break;
    case MacroCommand::Quit:
      player_.stop();
      script_.stop();
      break;
    case MacroCommand::Setup: MacroSetupDialog(profile_, folder(), &window_).DoModal(); break;
  }
  update();
}

void MacroController::start_record() {
  RecordMacroDialog dialog(folder(), profile_.type == SessionType::Display3270, to_window(profile_.express_application),
                           &window_);
  if (dialog.DoModal() == IDOK) {
    record_path_ = folder().path_of(dialog.name());
    recorder_.emplace(window_to_utf8(dialog.description()), from_window(dialog.express_application()));
  }
}

/// Write the record to its file. If there is an error, the record continues.
void MacroController::save_record() {
  if (write_file(record_path_, recorder_->finish(*session_))) {
    recorder_.reset();
  } else {
    window_.MessageBox(tr("The program cannot write the file %1.", record_path_), tr(kTitle), MB_ICONEXCLAMATION);
  }
}

void MacroController::play(const std::string& name) {
  if (session_ == nullptr || script_.running() || policies().locks(Lock::PlayMacros)) {
    return;
  }
  quiet_ = false;
  if (const auto content = load_macro(name); content && is_script(*content)) {
    player_.stop();
    if (Script script = Script::read(*content); permits(script, utf8_to_window(name))) {
      script_.start(std::move(script), name);
    }
  } else if (!player_.start(name, *session_)) {
    show_error();
  }
  update();
}

bool MacroController::play_text(const std::string& text) {
  if (session_ == nullptr || playing() || policies().locks(Lock::PlayMacros)) {
    return false;
  }
  quiet_ = true;
  const bool good = player_.start_text("of a different program", text, *session_);
  update();
  return good;
}

/// Tell the user why the macro stopped, if there is an error.
void MacroController::show_error() {
  if (failed() && !quiet_) {
    window_.MessageBox(translated(player_.error()), tr(kTitle), MB_ICONEXCLAMATION);
  }
}

void MacroController::connected(const std::string& macro) {
  const std::string& name = macro.empty() ? profile_.start_macro : macro;
  if (!name.empty() && !playing()) {
    play(name);
  }
}

/// Return true if the user permits a script. Lua has no functions for files and
/// programs, but the languages of Windows have them.
bool MacroController::permits(const Script& script, const CString& name) {
  if (script.language == "LUA" || std::ranges::count(permitted_, script.source) != 0) {
    return true;
  }
  if (window_.MessageBox(tr("The script %1 can change files and start programs on this computer. Play it only if you "
                            "know where it comes from.\n\nDo you want to play it?",
                            name),
                         tr(kTitle), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
    return false;
  }
  permitted_.push_back(script.source);
  return true;
}

void MacroController::script_ended() {
  const std::string error = script_.ended();
  update();
  if (!error.empty()) {
    window_.MessageBox(utf8_to_window(script_.name() + ". ") + translated(error), tr(kTitle), MB_ICONEXCLAMATION);
  }
}

ApiReply MacroController::answer_script(const ApiRequest& request) {
  return app().programs().service().answer(request, true);
}

std::optional<std::string> MacroController::ask_script(const std::string& prompt, bool hidden) {
  return ask_text(utf8_to_window(prompt), hidden);
}

/// Ask the user for a text.
/// @return No value if the user does not answer.
std::optional<std::string> MacroController::ask_text(const CString& prompt, bool hidden) {
  PasswordDialog dialog(tr("Input for a Macro"), prompt, tr("Stop the Macro"), &window_);
  dialog.set_visible(!hidden);
  return dialog.DoModal() == IDOK ? std::optional(window_to_utf8(dialog.text())) : std::nullopt;
}

bool MacroController::run() {
  if (!player_.playing() || session_ == nullptr) {
    return false;
  }
  player_.run(*session_, MacroPlayer::Clock::now());
  if (!player_.playing()) {
    update();
    show_error();
  }
  return true;
}

void MacroController::ask() {
  const auto question = player_.question();
  if (!question) {
    return;
  }
  const auto answer = ask_text(tr("The macro %1 needs a text for this field.", utf8_to_window(player_.name())),
                               question->hidden);
  // The macro can end while the dialog shows.
  if (player_.question()) {
    if (answer) {
      player_.answer(*answer);
    } else {
      player_.stop();
      update();
    }
  }
}

void MacroController::record(const Action& action) {
  if (recorder_ && !playing()) {
    recorder_->add(action, *session_);
  }
}

CString MacroController::status() const {
  if (player_.playing()) {
    return tr("The macro %1 plays.", utf8_to_window(player_.name()));
  }
  if (script_.running()) {
    return tr("The script %1 plays.", utf8_to_window(script_.name()));
  }
  if (recorder_) {
    return (recorder_->paused() ? tr("The record does not operate now.") : tr("The program records your input.")) +
           _T(" ") + file_title(record_path_) + _T(".");
  }
  return {};
}

std::optional<std::string> MacroController::load_macro(const std::string& name) {
  return read_file(folder().path_of(to_window(name)));
}

void MacroController::do_command(Command command) { view_.perform(command); }

/// Start a program after the user permits it. A macro file can come from a
/// different person.
bool MacroController::run_program(const std::string& command) {
  const CString text = utf8_to_window(command);
  if (window_.MessageBox(tr("The macro wants to start this program:\n\n%1\n\nDo you permit it?", text), tr(kTitle),
                         MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
    return false;
  }
  STARTUPINFO start{};
  start.cb = sizeof start;
  PROCESS_INFORMATION process{};
  CString line = text;  // Windows can change the text.
  const BOOL started = CreateProcess(nullptr, line.GetBuffer(0), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &process);
  line.ReleaseBuffer();
  if (started) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
  return started != FALSE;
}

}  // namespace openpcomm
