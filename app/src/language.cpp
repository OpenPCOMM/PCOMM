// SPDX-License-Identifier: AGPL-3.0-only
#include "language.h"

#include <algorithm>
#include <cstdlib>

#include "text.h"

namespace openpcomm {
namespace {

Translation current;
CFont current_font;  ///< The font for the windows. program_font() makes it.

/// Return a value from the header of the file of a language.
std::string header(const ProgramLanguage& language, std::string_view name) {
  return Translation(language.file.substr(0, language.file.find("\n\n"))).header(name);
}

/// Return the language of the user in the operating system.
/// @return Null if the program does not have it.
const ProgramLanguage* system_language() {
#ifdef _WIN32
  // Windows 95, 98 and NT 4 do not have GetUserDefaultUILanguage.
  using Function = LANGID(WINAPI*)();
  const auto function = reinterpret_cast<Function>(
      reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandle(_T("kernel32.dll")), "GetUserDefaultUILanguage")));
  const LANGID user = function != nullptr ? function() : ::GetUserDefaultLangID();
  const auto fits = [user](const ProgramLanguage& item) {
    return std::strtoul(header(item, "X-Windows-Language").c_str(), nullptr, 16) == PRIMARYLANGID(user);
  };
#else
  std::string user;
  for (const char* const name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    if (const char* const value = std::getenv(name); value != nullptr && *value != '\0') {
      user = value;
      break;
    }
  }
  const auto fits = [&user](const ProgramLanguage& item) { return user.substr(0, 2) == item.code.substr(0, 2); };
#endif
  const auto& all = program_languages();
  const auto found = std::ranges::find_if(all, fits);
  return found == all.end() ? nullptr : &*found;
}

}  // namespace

CString language_name(const ProgramLanguage& language) {
  return utf8_to_window(header(language, "X-Name"));
}

bool can_show([[maybe_unused]] const ProgramLanguage& language) {
#ifdef UNICODE
  return true;
#else
  const std::string letters = header(language, "X-Letters");
  return window_to_utf8(utf8_to_window(letters)) == letters;
#endif
}

void use_language(const std::string& code) {
  const auto& all = program_languages();
  const auto found = std::ranges::find(all, code, &ProgramLanguage::code);
  const ProgramLanguage* const language = code.empty() ? system_language() : found == all.end() ? nullptr : &*found;
  current = language != nullptr && can_show(*language) ? Translation(language->file) : Translation();
  current_font.DeleteObject();
}

const Translation& translation() { return current; }

CString tr(const char* english) { return utf8_to_window(current.find(english)); }
#ifdef UNICODE
CString tr(const wchar_t* english) { return utf8_to_window(current.find(to_utf8(english))); }
#endif
CString translated(const std::string& message) {
  // A message can have names in the code page of Windows. Keep them, if
  // there is no translation.
  const std::string out = current.message(message);
  return out == message ? to_window(message) : utf8_to_window(out);
}

CString put_values(const CString& format, std::initializer_list<CString> values) {
  CString out;
  for (int i = 0; i < format.GetLength(); ++i) {
    const int place = format[i] == _T('%') && i + 1 < format.GetLength() ? format[i + 1] - _T('1') : -1;
    if (place >= 0 && place < static_cast<int>(values.size())) {
      out += values.begin()[place];
      ++i;
    } else {
      out += format[i];
    }
  }
  return out;
}

BYTE program_charset() {
  const std::string charset = current.header("X-Charset");
  return charset.empty() ? static_cast<BYTE>(DEFAULT_CHARSET) : static_cast<BYTE>(std::atoi(charset.c_str()));
}

CFont& program_font() {
  if (current_font.GetSafeHandle() == nullptr) {
    const std::string name = current.header("X-Font");
    LOGFONT description{};
    description.lfHeight = 90;
    description.lfCharSet = program_charset();
    lstrcpyn(description.lfFaceName, utf8_to_window(name), LF_FACESIZE);
    if (name.empty() || current_font.CreatePointFontIndirect(&description) == FALSE) {
      current_font.CreateStockObject(DEFAULT_GUI_FONT);
    }
  }
  return current_font;
}

void translate_menu(CMenu& menu) {
  if (current.empty()) {
    return;
  }
  const int count = static_cast<int>(menu.GetMenuItemCount());
  for (int i = 0; i < count; ++i) {
    CString text;
    menu.GetMenuString(static_cast<UINT>(i), text, MF_BYPOSITION);
    CMenu* const inner = menu.GetSubMenu(i);
    if (inner != nullptr) {
      translate_menu(*inner);
    }
    if (text.IsEmpty()) {
      continue;
    }
    const UINT_PTR item = inner != nullptr ? reinterpret_cast<UINT_PTR>(inner->GetSafeHmenu()) : menu.GetMenuItemID(i);
    menu.ModifyMenu(static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | (inner != nullptr ? MF_POPUP : 0U), item,
                    tr(static_cast<LPCTSTR>(text)));
  }
}

}  // namespace openpcomm
