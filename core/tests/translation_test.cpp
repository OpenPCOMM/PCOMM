// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the translations and of the words in the operator information area.
#include "openpcomm/translation.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "openpcomm/oia.h"
#include "test.h"

namespace {

using openpcomm::Inhibit;
using openpcomm::KeyboardType;
using openpcomm::OperatorInfo;
using openpcomm::Translation;
using openpcomm::oia_text;
using openpcomm::with_values;

/// Return a small translation to German.
const Translation& german() {
  static const Translation out(R"(
# A comment.
msgid ""
msgstr ""
"Language: de\n"
"X-Name: Deutsch\n"

msgid "Cancel"
msgstr "Abbrechen"

msgid "No text"
msgstr ""

msgid "One\n\"two\""
msgstr "Eins\n"
"\"zwei\""

msgid "Insert"
msgstr "Einfügen"

msgid "Protected field"
msgstr "Geschütztes Feld"

msgid "Error"
msgstr "Fehler"

msgid "The program cannot read %1."
msgstr "Das Programm kann %1 nicht lesen."

msgid "The program cannot read the file %1."
msgstr "Das Programm kann die Datei %1 nicht lesen."

msgid "User %1 on %2"
msgstr "Auf %2: Benutzer %1"

msgid "The host does not answer."
msgstr "Der Host antwortet nicht."

msgid "%1, %2"
msgstr "%1 und %2"
)");
  return out;
}

/// Return the number of characters of a text in UTF-8.
std::ptrdiff_t characters(const std::string& text) {
  return std::ranges::count_if(text, [](char byte) { return (byte & 0xc0) != 0x80; });
}

TEST(values_replace_their_places) {
  CHECK_EQ(with_values("%2 of %1", {"ten", "1"}), std::string("1 of ten"));
  // A value can look like a place. It does not change.
  CHECK_EQ(with_values("%1, %2", {"%2", "b"}), std::string("%2, b"));
  CHECK_EQ(with_values("100% of %3", {"a"}), std::string("100% of %3"));
}

TEST(a_translation_reads_its_file) {
  CHECK_EQ(german().header("Language"), std::string("de"));
  CHECK_EQ(german().header("X-Name"), std::string("Deutsch"));
  CHECK_EQ(german().header("Name"), std::string());
  CHECK_EQ(german().find("Cancel"), std::string("Abbrechen"));
  CHECK_EQ(german().find("One\n\"two\""), std::string("Eins\n\"zwei\""));
  // A text without a translation stays in English.
  CHECK_EQ(german().find("No text"), std::string("No text"));
  CHECK_EQ(german().find(""), std::string());
  CHECK(Translation().empty());
  CHECK_EQ(Translation().message("Cancel"), std::string("Cancel"));
}

TEST(a_translation_accepts_an_incorrect_file) {
  for (const char* const text : {"msgid", "msgid \"", "msgstr \"a\"", "\"a\"", "msgid \"a\\", "msgid \"a\"\nmsgstr \"\\\""}) {
    CHECK_EQ(Translation(text).message("b"), std::string("b"));
  }
}

TEST(a_complete_message_gets_its_translation) {
  CHECK_EQ(german().message("User SYD on PUB400"), std::string("Auf PUB400: Benutzer SYD"));
  // The most exact pattern is first.
  CHECK_EQ(german().message("The program cannot read the file a.ws."),
           std::string("Das Programm kann die Datei a.ws nicht lesen."));
  CHECK_EQ(german().message("The program cannot read a.ws."), std::string("Das Programm kann a.ws nicht lesen."));
  // Each sentence has its own translation.
  CHECK_EQ(german().message("The program cannot read the file a. b.ws. The host does not answer."),
           std::string("Das Programm kann die Datei a. b.ws nicht lesen. Der Host antwortet nicht."));
  CHECK_EQ(german().message("An unknown text. 12"), std::string("An unknown text. 12"));
  // A pattern needs more than punctuation, but this one has a translation for its value.
  CHECK_EQ(german().message("Cancel, Insert"), std::string("Abbrechen und Einfügen"));
}

TEST(the_information_area_keeps_its_positions_in_each_language) {
  OperatorInfo info;
  info.owner = OperatorInfo::Owner::Application;
  info.inhibit = Inhibit::ProtectedField;
  info.lu_name = "LU1";
  CHECK_EQ(oia_text(info, KeyboardType::Keyboard3270), std::string("TA     X  Protected field               LU1"));
  const std::string off = oia_text(info, KeyboardType::Keyboard3270, german());
  CHECK_EQ(off, std::string("TA     X  Geschütztes Feld                LU1"));
  info.insert = true;
  const std::string on = oia_text(info, KeyboardType::Keyboard3270, german());
  CHECK_EQ(on, std::string("TA     X  Geschütztes Feld      Einfügen  LU1"));
  CHECK_EQ(characters(on), characters(off));
  info.inhibit = Inhibit::OperatorError;
  info.error_code = 5;
  CHECK_EQ(oia_text(info, KeyboardType::Keyboard5250, german()).substr(7, 12), std::string("X  Fehler 5 "));
}

TEST(each_translation_has_the_same_texts) {
  std::size_t texts = 0;
  int files = 0;
  for (const auto& entry : std::filesystem::directory_iterator(OPENPCOMM_TRANSLATIONS)) {
    if (entry.path().extension() != ".po") {
      continue;
    }
    std::ifstream in(entry.path(), std::ios::binary);
    const Translation language(std::string(std::istreambuf_iterator<char>(in), {}));
    CHECK_EQ(language.header("Language"), entry.path().stem().string());
    CHECK(!language.header("X-Name").empty());
    texts = texts == 0 ? language.texts().size() : texts;
    CHECK_EQ(language.texts().size(), texts);
    // A message with a value has a translation in each language.
    CHECK(language.message("The program cannot read the file a.ws.") != "The program cannot read the file a.ws.");
    ++files;
  }
  CHECK(files >= 6);
  CHECK(texts > 1000);
}

}  // namespace
