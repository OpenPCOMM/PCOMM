// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_definition.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <sstream>

namespace openpcomm {

namespace {

/// The characters X'80' to X'FF' of the PC code page 850.
constexpr char32_t kCodePage850[] =
    U"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒáíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐└┴┬├─┼ãÃ╚╔╩╦╠═╬¤"
    U"ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀ÓßÔÒõÕµþÞÚÛÙýÝ¯´\u00AD±‗¾¶§÷¸°¨·¹³²■\u00A0";
static_assert(std::size(kCodePage850) == 129);

/// The names of the characters that are not letters, with their characters.
constexpr struct {
  const char* name;
  char32_t character;
} kCharacterNames[] = {
    {"SPACE", U' '}, {"EXCLAMATION_POINT", U'!'}, {"QUOTATION_MARKS", U'"'}, {"NUMBER_SIGN", U'#'},
    {"DOLLAR_SIGN", U'$'}, {"PERCENT_SIGN", U'%'}, {"AMPERSAND", U'&'}, {"APOSTROPHE", U'\''},
    {"LEFT_PARENTHESIS", U'('}, {"RIGHT_PARENTHESIS", U')'}, {"ASTERISK", U'*'}, {"PLUS_SIGN", U'+'},
    {"COMMA", U','}, {"HYPHEN", U'-'}, {"PERIOD", U'.'}, {"SLASH", U'/'}, {"ZERO", U'0'}, {"ONE", U'1'},
    {"TWO", U'2'}, {"THREE", U'3'}, {"FOUR", U'4'}, {"FIVE", U'5'}, {"SIX", U'6'}, {"SEVEN", U'7'},
    {"EIGHT", U'8'}, {"NINE", U'9'}, {"COLON", U':'}, {"SEMICOLON", U';'}, {"LESS_THAN_SIGN", U'<'},
    {"EQUAL_SIGN", U'='}, {"GREATER_THAN_SIGN", U'>'}, {"QUESTION_MARK", U'?'}, {"AT_SIGN", U'@'},
    {"LEFT_BRACKET", U'['}, {"BACKSLASH", U'\\'}, {"RIGHT_BRACKET", U']'}, {"CIRCUMFLEX_ACCENT", U'^'},
    {"UNDERLINE", U'_'}, {"GRAVE_ACCENT", U'`'}, {"LEFT_BRACE", U'{'}, {"VERTICAL_BAR", U'|'},
    {"RIGHT_BRACE", U'}'}, {"TILDE_ACCENT", U'~'}, {"POUND_SIGN", U'£'}, {"MULTIPLY_SIGN", U'×'},
    {"ORDINAL_INDICATOR_FEMININE", U'ª'}, {"ORDINAL_INDICATOR_MASCULINE", U'º'}, {"QUESTION_MARK_INVERTED", U'¿'},
    {"REGISTERED_TRADEMARK_SYMBOL", U'®'}, {"LOGICAL_NOT", U'¬'}, {"ONE_HALF", U'½'}, {"ONE_QUARTER", U'¼'},
    {"EXCLAMATION_POINT_INVERTED", U'¡'}, {"LEFT_ANGLE_QUOTES", U'«'}, {"RIGHT_ANGLE_QUOTES", U'»'},
    {"COPYRIGHT_SYMBOL", U'©'}, {"CENT_SIGN", U'¢'}, {"YEN_SIGN", U'¥'}, {"VERTICAL_LINE_BROKEN", U'¦'},
    {"MICRO_SYMBOL", U'µ'}, {"ACUTE_ACCENT", U'´'}, {"SYLLABLE_HYPHEN", U'\u00AD'}, {"PLUS_OR_MINUS_SIGN", U'±'},
    {"THREE_QUARTERS", U'¾'}, {"PARAGRAPH_SYMBOL", U'¶'}, {"SECTION_SYMBOL", U'§'}, {"DIVIDE_SIGN", U'÷'},
    {"DEGREE_SYMBOL", U'°'}, {"ONE_SUPERSCRIPT", U'¹'}, {"TWO_SUPERSCRIPT", U'²'}, {"THREE_SUPERSCRIPT", U'³'},
    {"REQUIRED_SPACE", U'\u00A0'}, {"INTERNATIONAL_CURRENCY_SYMBOL", U'¤'}, {"SHARP_S_SMALL", U'ß'},
    {"OVERLINE", U'¯'}, {"CEDILLA", U'¸'}, {"DIAERESIS", U'¨'}, {"MIDDLE_DOT_ACCENT", U'·'}};

/// The letters with an accent. The name of one is the letter, the accent,
/// and CAPITAL or SMALL.
constexpr struct {
  const char* accent;
  const char* letters;       ///< The letters without the accent.
  const char32_t* capital;  ///< The same letters with the accent.
  const char32_t* small;
} kAccents[] = {{"ACUTE", "AEIOUY", U"ÁÉÍÓÚÝ", U"áéíóúý"},
                {"GRAVE", "AEIOU", U"ÀÈÌÒÙ", U"àèìòù"},
                {"CIRCUMFLEX", "AEIOU", U"ÂÊÎÔÛ", U"âêîôû"},
                {"DIAERESIS", "AEIOUY", U"ÄËÏÖÜŸ", U"äëïöüÿ"},
                {"TILDE", "ANO", U"ÃÑÕ", U"ãñõ"},
                {"OVERCIRCLE", "A", U"Å", U"å"},
                {"CEDILLA", "C", U"Ç", U"ç"},
                {"SLASH", "O", U"Ø", U"ø"}};
/// The letters with a longer name: the name, the capital and the small one.
constexpr struct {
  const char* name;
  char32_t capital, small;
} kLetters[] = {{"AE_DIPTHONG", U'Æ', U'æ'}, {"ETH_ICELANDIC", U'Ð', U'ð'}, {"THORN_ICELANDIC", U'Þ', U'þ'}};

/// Return the character with a name, or 0.
char32_t character_of(const std::string& name) {
  const auto found = std::ranges::find(kCharacterNames, name, [](const auto& item) { return std::string(item.name); });
  if (found != std::end(kCharacterNames)) {
    return found->character;
  }
  const bool capital = name.ends_with("_CAPITAL");
  if (!capital && !name.ends_with("_SMALL")) {
    return 0;
  }
  const std::string letter = name.substr(0, name.rfind('_'));
  if (letter.size() == 1 && std::isupper(static_cast<unsigned char>(letter[0])) != 0) {
    return static_cast<char32_t>(letter[0]) + (capital ? 0 : U'a' - U'A');
  }
  for (const auto& item : kLetters) {
    if (letter == item.name) {
      return capital ? item.capital : item.small;
    }
  }
  for (const auto& item : kAccents) {
    if (letter.size() > 2 && letter.substr(1) == std::string("_") + item.accent) {
      const std::size_t place = std::string(item.letters).find(letter[0]);
      return place == std::string::npos ? 0 : (capital ? item.capital : item.small)[place];
    }
  }
  return 0;
}

bool is_hex(const std::string& text) {
  return text.size() == 2 && std::ranges::all_of(text, [](unsigned char c) { return std::isxdigit(c) != 0; });
}
bool is_number(const std::string& text) {
  return !text.empty() && std::ranges::all_of(text, [](unsigned char c) { return std::isdigit(c) != 0; });
}

/// Return a text without the spaces at its ends.
std::string trimmed(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r\f\x1a"), last = text.find_last_not_of(" \t\r\f\x1a");
  return first == std::string::npos ? "" : text.substr(first, last - first + 1);
}

/// Remove the comments of a file. The line ends stay.
std::string without_comments(const std::string& text) {
  std::string out;
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t start = text.find("/*", at);
    out += text.substr(at, start - at);
    if (start == std::string::npos) {
      break;
    }
    const std::size_t end = text.find("*/", start + 2);
    const std::string comment = text.substr(start, end == std::string::npos ? end : end + 2 - start);
    out += ' ' + std::string(static_cast<std::size_t>(std::ranges::count(comment, '\n')), '\n');
    at = start + comment.size();
  }
  return out;
}

/// Return true if the program uses a field as a control code. An error in a
/// different field has no effect.
bool is_used(const std::string& name) {
  static constexpr const char* kCodes[] = {"START_JOB", "END_JOB", "CARRIAGE_RETURN", "LINE_FEED", "FORM_FEED",
                                           "SET_PAGE_LENGTH", "SET_VARIABLE_LINE_DENSITY", "FORWARD_HORIZONTAL_SKIP",
                                           "FORWARD_VERTICAL_STEP_FEED", "SET_PORTRAIT_ORIENT",
                                           "SET_LANDSCAPELEFT_ORIENT"};
  static constexpr const char* kStarts[] = {"SELECT_DRAWER", "START_HIGHLIGHT_", "END_HIGHLIGHT_", "START_COLOR_",
                                            "END_COLOR_", "START_DOUBLE_", "END_DOUBLE_"};
  return std::ranges::find(kCodes, name) != std::end(kCodes) || name.ends_with("_PER_INCH") ||
         std::ranges::any_of(kStarts, [&](const char* start) { return name.starts_with(start); });
}

}  // namespace

// ---------------------------------------------------------------------------
// PrinterDefinition

PrinterDefinition::PrinterDefinition(const std::string& text, const CodePage& host) : host_(host) {
  for (char32_t code = 0x20; code < 0x100; ++code) {
    const char32_t character = code < 0x80 ? code : kCodePage850[code - 0x80];
    characters_[character] = {static_cast<std::uint8_t>(code)};
  }
  // These codes are the same for almost all printers.
  for (const auto& [name, byte] : {std::pair{"CARRIAGE_RETURN", 0x0d}, std::pair{"LINE_FEED", 0x0a}, std::pair{"FORM_FEED", 0x0c}}) {
    codes_[name] = {{Part::Kind::Byte, static_cast<std::uint8_t>(byte)}};
  }
  if (text.starts_with("%PDF")) {
    problem_ = "This is a document, and not a printer definition file.";
    return;
  }
  std::istringstream in(without_comments(text));
  std::string line;
  int number = 1, first = 1;
  for (std::string next; std::getline(in, next); ++number) {
    line += ' ' + trimmed(next);
    if (line.ends_with(',')) {
      // A comma at the end continues the line.
      line.pop_back();
      continue;
    }
    read_line(trimmed(line), first);
    line.clear();
    first = number + 1;
  }
  read_line(trimmed(line), first);
  if (problem_.empty() && fields_.empty()) {
    problem_ = "This file has no printer definition.";
  }
}

/// Keep the first error.
/// @param line   The number of the line.
/// @param cause  A sentence about the error.
void PrinterDefinition::fail(int line, const std::string& cause) {
  if (problem_.empty()) {
    problem_ = "Line " + std::to_string(line) + ": " + cause;
  }
}

/// Use one line of the file.
/// @param line    The line without comments.
/// @param number  Its number.
void PrinterDefinition::read_line(std::string line, int number) {
  constexpr std::size_t kMacroName = 3;
  if (line.empty() || line == "BEGIN_MACROS" || line == "END_MACROS") {
    return;
  }
  std::istringstream words(line);
  std::string name, word;
  words >> name >> word;
  if (word == "EQU") {
    Parts parts;
    std::string rest;
    std::getline(words, rest);
    if (name.size() != kMacroName || !read_parts(rest, parts)) {
      fail(number, "The definition of the macro \"" + name + "\" is not correct.");
    }
    macros_[name] = parts;
    return;
  }
  const std::size_t equal = line.find('=');
  if (equal == std::string::npos) {
    fail(number, "This line has no \"=\" and no \"EQU\".");
    return;
  }
  read_field(trimmed(line.substr(0, equal)), trimmed(line.substr(equal + 1)), number);
}

/// Use one definition.
/// @param name    The text before the equal sign.
/// @param text    The text after it.
/// @param number  The number of the line.
void PrinterDefinition::read_field(const std::string& name, const std::string& text, int number) {
  constexpr std::size_t kEbcdic = 7;  // The length of EBCDIC_.
  fields_[name] = text;
  char32_t character = character_of(name);
  if (is_hex(name)) {
    const auto code = static_cast<std::uint8_t>(std::stoi(name, nullptr, 16));
    character = code < 0x20 ? 0 : code < 0x80 ? code : kCodePage850[code - 0x80];
  } else if (name.starts_with("EBCDIC_") && is_hex(name.substr(kEbcdic))) {
    character = host_.to_unicode(static_cast<std::uint8_t>(std::stoi(name.substr(kEbcdic), nullptr, 16)));
  }
  if (character == 0 && !is_used(name)) {
    return;
  }
  Parts parts;
  if (!read_parts(text, parts)) {
    fail(number, "The value of \"" + name + "\" is not correct.");
    return;
  }
  if (character == 0) {
    codes_[name] = parts;
    return;
  }
  Bytes bytes;
  std::ranges::transform(parts, std::back_inserter(bytes), &Part::byte);
  characters_[character] = bytes;
}

/// Read macros, hexadecimal numbers, decimal numbers and characters.
/// @param text  The parts, with spaces between them.
/// @param out   Gets the parts.
/// @return False if a part is not correct.
bool PrinterDefinition::read_parts(const std::string& text, Parts& out) {
  using Kind = Part::Kind;
  static const std::map<std::string, Kind> kParameters = {
      {"value", Kind::Value}, {"byte-value", Kind::Value}, {"word-value(HL)", Kind::HighLow},
      {"word-value(LH)", Kind::LowHigh}, {"decimal-characters", Kind::Decimal}, {"decimal-character", Kind::Decimal},
      {"decimal", Kind::Decimal}};
  std::istringstream words(text);
  for (std::string word; words >> word;) {
    if (const auto macro = macros_.find(word); macro != macros_.end()) {
      out.insert(out.end(), macro->second.begin(), macro->second.end());
    } else if (const auto parameter = kParameters.find(word); parameter != kParameters.end()) {
      out.push_back({parameter->second, 0});
    } else if (word.size() == 1) {
      out.push_back({Kind::Byte, static_cast<std::uint8_t>(word[0])});
    } else if (is_hex(word)) {
      out.push_back({Kind::Byte, static_cast<std::uint8_t>(std::stoi(word, nullptr, 16))});
    } else if (word.size() == 3 && is_number(word) && std::stoi(word) < 0x100) {
      out.push_back({Kind::Byte, static_cast<std::uint8_t>(std::stoi(word))});
    } else {
      return false;
    }
  }
  return true;
}

bool PrinterDefinition::has(const std::string& field) const {
  const auto found = codes_.find(field);
  return found != codes_.end() && !found->second.empty();
}

Bytes PrinterDefinition::code(const std::string& field, int value) const {
  Bytes out;
  const auto found = codes_.find(field);
  if (found == codes_.end()) {
    return out;
  }
  const auto low = static_cast<std::uint8_t>(value), high = static_cast<std::uint8_t>(value >> 8);
  for (const Part& part : found->second) {
    switch (part.kind) {
      case Part::Kind::Byte: out.push_back(part.byte); break;
      case Part::Kind::Value: out.push_back(low); break;
      case Part::Kind::HighLow: append(out, Bytes{high, low}); break;
      case Part::Kind::LowHigh: append(out, Bytes{low, high}); break;
      case Part::Kind::Decimal: {
        const std::string digits = std::to_string(value);
        out.insert(out.end(), digits.begin(), digits.end());
        break;
      }
    }
  }
  return out;
}

int PrinterDefinition::number(const std::string& field, int usual) const {
  const std::string text = word(field);
  // Two digits are a hexadecimal number, and three are a decimal one.
  return is_hex(text) ? std::stoi(text, nullptr, 16) : is_number(text) && text.size() < 6 ? std::stoi(text) : usual;
}

std::string PrinterDefinition::word(const std::string& field) const {
  const auto found = fields_.find(field);
  return found == fields_.end() ? "" : found->second;
}

std::map<int, std::string> PrinterDefinition::sizes(const std::string& end) const {
  constexpr double kCondensed = 17.1;  // The field for 17 has this size.
  const std::string start = "SET_";
  std::map<int, std::string> out;
  for (const auto& [name, parts] : codes_) {
    if (name.starts_with(start) && name.ends_with(end) && !parts.empty()) {
      const double count = std::strtod(name.c_str() + start.size(), nullptr);
      if (count >= 1) {
        out[static_cast<int>(kInch / (count == 17 && end == "_CHARACTERS_PER_INCH" ? kCondensed : count) + 0.5)] = name;
      }
    }
  }
  return out;
}

const Bytes& PrinterDefinition::character(char32_t character) const {
  const auto found = characters_.find(character);
  return found == characters_.end() ? unknown_ : found->second;
}

// ---------------------------------------------------------------------------
// DefinitionOutput

namespace {

/// Moves the print head of the printer, and keeps the state of the printer.
class PrintHead {
 public:
  explicit PrintHead(const PrinterDefinition& definition)
      : definition_(definition),
        pitches_(definition.sizes("_CHARACTERS_PER_INCH")),
        heights_(definition.sizes("_LINES_PER_INCH")) {}

  void send(ByteView data) { append(out_, data); }
  void send(const std::string& field, int value = 0) { append(out_, definition_.code(field, value)); }

  void start_page(const PrintPage& page);
  void print(const PrintPage& page, const PrintRun& run);
  void end_page();

  std::string result() const { return {out_.begin(), out_.end()}; }

 private:
  void set_height(int height);
  void set_pitch(int pitch);
  void move_to(int x, int y);
  int step(const std::string& code, const std::string& unit, int distance);
  void send_style(const PrintStyle& style, const char* start, const char* highlight);

  const PrinterDefinition& definition_;
  const std::map<int, std::string> pitches_, heights_;
  Bytes out_;
  int x_ = 0, y_ = 0;
  int pitch_ = 0, height_ = 0;  ///< The sizes of the printer now, or 0 before the first code.
  int drawer_ = 0, length_ = 0;
};

/// Return the name of the nearest color that a printer can have, or nullptr
/// for black.
const char* color_name(std::uint32_t rgb) {
  static constexpr const char* kNames[] = {nullptr, "BLUE", "GREEN", "CYAN", "RED", "MAGENTA", "YELLOW", "WHITE"};
  return kNames[(rgb >> 23 & 1) << 2 | (rgb >> 15 & 1) << 1 | (rgb >> 7 & 1)];
}

/// Select the drawer and the length of the page.
void PrintHead::start_page(const PrintPage& page) {
  if (page.drawer != drawer_ && page.drawer > 0) {
    drawer_ = page.drawer;
    send("SELECT_DRAWER" + std::to_string(drawer_));
  }
  if (!page.runs.empty()) {
    set_height(page.runs.front().height);
  }
  if (page.paper.height == length_ || !definition_.has("SET_PAGE_LENGTH")) {
    return;
  }
  length_ = page.paper.height;
  const std::string unit = definition_.word("PAGE_LENGTH_TYPE?");
  const int size = unit == "INCH" ? kInch : unit == "6INCH" || height_ == 0 ? kInch / 6 : height_;
  send("SET_PAGE_LENGTH", std::max((length_ + size / 2) / size, 1));
}

/// Set the distance between two lines to the nearest one of the printer.
void PrintHead::set_height(int height) {
  constexpr int kUsualRatio = 72, kLargest = 255;
  if (definition_.has("SET_VARIABLE_LINE_DENSITY")) {
    const int unit = kInch / std::clamp(definition_.number("LINE_SPACING_RATIO", kUsualRatio), 1, static_cast<int>(kInch));
    const int value = std::clamp((height + unit / 2) / unit, 1, kLargest);
    if (height_ != value * unit) {
      height_ = value * unit;
      send("SET_VARIABLE_LINE_DENSITY", value);
    }
  } else if (heights_.empty()) {
    height_ = std::max(height, 1);
  } else {
    const auto nearest = std::ranges::min_element(heights_, {}, [height](const auto& item) { return std::abs(item.first - height); });
    if (height_ != nearest->first) {
      height_ = nearest->first;
      send(nearest->second);
    }
  }
}

/// Set the width of a character. The text must not be too wide for the paper,
/// thus the function prefers a smaller size.
void PrintHead::set_pitch(int pitch) {
  constexpr int kTolerance = 2;
  if (pitches_.empty()) {
    pitch_ = pitch;
    return;
  }
  auto found = pitches_.upper_bound(pitch + kTolerance);
  found = found == pitches_.begin() ? found : std::prev(found);
  if (pitch_ != found->first) {
    pitch_ = found->first;
    send(found->second);
  }
}

/// Send the code for a small step.
/// @param code      The field with the code.
/// @param unit      The field with the number of steps in one inch.
/// @param distance  The distance in 1/1440 inch.
/// @return The distance of the step, or 0 if the printer cannot do it.
int PrintHead::step(const std::string& code, const std::string& unit, int distance) {
  const int steps = definition_.number(unit, 0), count = distance * steps / kInch;
  if (count <= 0 || !definition_.has(code)) {
    return 0;
  }
  send(code, count);
  return count * kInch / steps;
}

/// Move the print head to a place. The printer can go back only on one line.
void PrintHead::move_to(int x, int y) {
  // The calculation of a place can be a little different from the sum of the
  // characters.
  constexpr int kPartOfCharacter = 8;
  if (std::abs(x - x_) <= pitch_ / kPartOfCharacter) {
    x = x_;
  }
  const int lines = std::max(y - y_, 0) / height_;
  for (int i = 0; i < lines; ++i) {
    send("LINE_FEED");
  }
  y_ += lines * height_;
  if (const int rest = y - y_; rest > 0) {
    if (const int distance = step("FORWARD_VERTICAL_STEP_FEED", "VERTICAL_PEL", rest); distance > 0) {
      y_ += distance;
    } else if (rest > height_ / 2) {
      send("LINE_FEED");
      y_ += height_;
    }
  }
  if (x < x_) {
    send("CARRIAGE_RETURN");
    x_ = 0;
  }
  const int spaces = (x - x_) / pitch_, rest = (x - x_) % pitch_;
  for (int i = 0; i < spaces; ++i) {
    send(definition_.character(U' '));
  }
  x_ += spaces * pitch_;
  if (const int distance = step("FORWARD_HORIZONTAL_SKIP", "HORIZONTAL_PEL", rest); distance > 0) {
    x_ += distance;
  } else if (rest > pitch_ / 2) {
    send(definition_.character(U' '));
    x_ += pitch_;
  }
}

/// Send the codes for the appearance of a run.
/// @param style      The appearance.
/// @param start      START_ or END_.
/// @param highlight  The same text with HIGHLIGHT_.
void PrintHead::send_style(const PrintStyle& style, const char* start, const char* highlight) {
  for (const auto& [active, name] : {std::pair{style.bold, "INTENSE"}, std::pair{style.underline, "UNDERLINE"},
                                     std::pair{style.reverse, "REVERSE_VIDEO"}}) {
    if (active) {
      send(std::string(highlight) + name);
    }
  }
  if (const char* const color = color_name(style.color); color != nullptr) {
    send(std::string(start) + "COLOR_" + color);
  }
  if (style.stretched) {
    // Files have the two names.
    const std::string name = std::string(start) + "DOUBLE_WIDTH_CHARACTER";
    send(definition_.has(name) ? name : name + "S");
  }
}

/// Print characters, or send data to the printer.
/// @param page  The page. A printer with continuous forms has its own margins,
///              thus the margins of the page are then not in the data.
/// @param run   The characters.
void PrintHead::print(const PrintPage& page, const PrintRun& run) {
  const int width = run.style.stretched ? run.pitch / 2 : run.pitch;
  set_height(run.height);
  set_pitch(width);
  const bool sheets = definition_.has_sheets();
  const int left = sheets ? 0 : page.left, top = sheets ? 0 : page.top;
  // All places become larger or smaller together with the characters. Lines
  // keep their places if the printer can do small steps.
  const int line = definition_.has("FORWARD_VERTICAL_STEP_FEED") ? run.height : height_;
  const auto scaled = [](int place, int size, int old) { return static_cast<int>(static_cast<std::int64_t>(place) * size / std::max(old, 1)); };
  move_to(scaled(run.x - left, pitch_, width), scaled(run.y - top, line, run.height));
  if (!run.data.empty()) {
    // The host counts one column for each byte.
    send(run.data);
    x_ += static_cast<int>(run.data.size()) * pitch_;
    return;
  }
  send_style(run.style, "START_", "START_HIGHLIGHT_");
  for (const char32_t character : run.text) {
    send(definition_.character(character));
  }
  send_style(run.style, "END_", "END_HIGHLIGHT_");
  x_ += static_cast<int>(run.text.size()) * (run.style.stretched ? 2 * pitch_ : pitch_);
}

void PrintHead::end_page() {
  send("FORM_FEED");
  x_ = y_ = 0;
}

}  // namespace

std::string DefinitionOutput::write(const PrintDocument& document) const {
  PrintHead head(definition_);
  head.send("START_JOB");
  head.send(landscape_ ? "SET_LANDSCAPELEFT_ORIENT" : "SET_PORTRAIT_ORIENT");
  for (const PrintPage& page : document.pages) {
    head.start_page(page);
    // The printer cannot move the paper back.
    std::vector<const PrintRun*> runs;
    for (const PrintRun& run : page.runs) {
      runs.push_back(&run);
    }
    std::ranges::stable_sort(runs, {}, [](const PrintRun* run) { return run->y; });
    for (const PrintRun* const run : runs) {
      head.print(page, *run);
    }
    if (&page != &document.pages.back() || definition_.word("FORM_FEED_AT_END_OF_JOB") != "NONE") {
      head.end_page();
    }
  }
  head.send("END_JOB");
  return head.result();
}

}  // namespace openpcomm
