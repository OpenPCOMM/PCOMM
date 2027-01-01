// SPDX-License-Identifier: AGPL-3.0-only
// The language of the program: the texts of the windows, and the choice of
// the user. The folder translations has one file for each language.
#pragma once

#include <afxwin.h>

#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "openpcomm/translation.h"

/// Mark a text of a table for the tool that collects the texts. The program
/// translates the text with tr() when it shows it.
#define N_(text) _T(text)

namespace openpcomm {

/// A language that the program has.
struct ProgramLanguage {
  std::string_view code;  ///< The code, for example pt_BR.
  std::string_view file;  ///< The content of the .po file.
};

/// Return the languages, without English. The build makes this list from the
/// files in the folder translations.
const std::vector<ProgramLanguage>& program_languages();

/// Return the name of a language in the language itself.
CString language_name(const ProgramLanguage& language);

/// Return true if this Windows can show the letters of a language. The ANSI
/// program can show only the letters in the code page of Windows.
bool can_show(const ProgramLanguage& language);

/// Use a language for all texts from now.
/// @param code  The code of a language, "en" for English, or an empty text
///              for the language of the user in Windows.
void use_language(const std::string& code);

/// Return the texts of the language in use.
const Translation& translation();

/// Translate a text of the program.
CString tr(const char* english);
#ifdef UNICODE
CString tr(const wchar_t* english);
#endif
/// Translate a message of a library. It can have names and numbers in it.
CString translated(const std::string& message);

/// Change a value for a text. The type of the value can be a text or a number.
template <typename Value>
CString to_value(const Value& value) {
  if constexpr (std::is_same_v<Value, TCHAR>) {
    return CString(value, 1);
  } else if constexpr (std::is_integral_v<Value>) {
    return CString(std::to_string(value).c_str());
  } else {
    return CString(value);
  }
}

/// Put values in the places %1 to %9 of a text that is translated.
CString put_values(const CString& format, std::initializer_list<CString> values);

/// Translate a text that has places for values.
/// @param english  The text, for example "The program cannot read the file %1."
/// @param values   The texts or the numbers for %1, %2 and so on.
template <typename... Values>
  requires(sizeof...(Values) > 0)
CString tr(const char* english, const Values&... values) {
  return put_values(tr(english), {to_value(values)...});
}

/// Return the font for the windows of the program. Some languages need a font
/// of their own, which the headers X-Font and X-Charset give.
CFont& program_font();

/// Return the character set of the fonts for the language in use.
BYTE program_charset();

/// Translate all items of a menu and of the menus in it.
void translate_menu(CMenu& menu);

}  // namespace openpcomm
