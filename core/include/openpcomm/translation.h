// SPDX-License-Identifier: AGPL-3.0-only
// The texts of the program in a different language. The English text is the
// key. A text without a translation stays in English.
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace openpcomm {

/// Put values in the places %1 to %9 of a text.
/// @param format  The text with the places.
/// @param values  The values. %1 is the first one.
std::string with_values(std::string_view format, const std::vector<std::string>& values);

/// The translated texts of one language, from a file in the format of gettext.
class Translation {
 public:
  /// Make a translation that gives each text in English.
  Translation() = default;
  /// Read a .po file. It can have the parts msgid and msgstr.
  /// @param po  The content of the file, in UTF-8.
  explicit Translation(std::string_view po);

  /// Return a value from the header of the file, or an empty text.
  /// @param name  The name of the value, for example Language.
  std::string header(std::string_view name) const;
  /// Return true if the translation has no texts.
  bool empty() const { return texts_.empty(); }
  /// Return the translation of a text, or the same text if there is none.
  std::string find(const std::string& english) const;
  /// Translate a message that is complete. The message can have names and
  /// numbers in it, and it can have more than one sentence.
  std::string message(const std::string& english) const;
  /// Return all texts, with the English text as the key.
  const std::unordered_map<std::string, std::string>& texts() const { return texts_; }

 private:
  /// An English text with places for values.
  struct Pattern {
    std::vector<std::string> parts;  ///< The text between the places.
    std::vector<int> places;         ///< The number of each place, from 1.
    std::size_t letters;             ///< The number of characters that must agree.
    const std::string* translated;
  };

  static Pattern pattern(const std::string& english, const std::string& translated);
  static bool match(const Pattern& pattern, std::string_view text, std::vector<std::string>& values);
  bool translate(const std::string& english, std::string& out) const;
  bool translate_sentences(const std::string& english, std::string& out) const;
  bool translate_pattern(const std::string& english, std::string& out) const;

  std::unordered_map<std::string, std::string> texts_;
  std::vector<Pattern> patterns_;  ///< The most exact one is first.
};

}  // namespace openpcomm
