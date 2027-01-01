// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/vt_keyboard.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr char32_t kUnknown = 0xfffd;
constexpr std::uint8_t kEscape = 0x1b;

/// A code that has a different character than in ISO 8859-1.
struct Difference {
  std::uint8_t code;
  char32_t character;
};

constexpr Difference kDecMultinational[] = {
    {0xa0, kUnknown}, {0xa4, kUnknown}, {0xa6, kUnknown}, {0xa8, 0x00a4},   {0xac, kUnknown}, {0xad, kUnknown},
    {0xae, kUnknown}, {0xaf, kUnknown}, {0xb4, kUnknown}, {0xb8, kUnknown}, {0xbe, kUnknown}, {0xd0, kUnknown},
    {0xd7, 0x0152},   {0xdd, 0x0178},   {0xde, kUnknown}, {0xf0, kUnknown}, {0xf7, 0x0153},   {0xfd, 0x00ff},
    {0xfe, kUnknown}, {0xff, kUnknown},
};

constexpr Difference kLatin9[] = {
    {0xa4, 0x20ac}, {0xa6, 0x0160}, {0xa8, 0x0161}, {0xb4, 0x017d},
    {0xb8, 0x017e}, {0xbc, 0x0152}, {0xbd, 0x0153}, {0xbe, 0x0178},
};

/// Return the character of an 8-bit code in a set with differences.
template <std::size_t N>
constexpr char32_t decode_with(const Difference (&table)[N], std::uint8_t byte) {
  const auto found = std::ranges::find(table, byte, &Difference::code);
  return found == std::end(table) ? byte : found->character;
}

/// The characters that one accent makes: pairs of a letter and its result.
struct Accent {
  char32_t key;
  std::u32string_view pairs;
};

constexpr Accent kAccents[] = {
    {U'`', U"AÀEÈIÌOÒUÙaàeèiìoòuù"},
    {U'\'', U"AÁEÉIÍOÓUÚYÝaáeéiíoóuúyý"},
    {U'^', U"AÂEÊIÎOÔUÛaâeêiîoôuû"},
    {U'~', U"AÃNÑOÕaãnñoõ"},
    {U'"', U"AÄEËIÏOÖUÜYŸaäeëiïoöuüyÿ"},
    {U'*', U"AÅaå"},
    {U',', U"CÇcç"},
    {U'/', U"OØoø"},
    {U'<', U"SŠZŽsšzž"},
};

/// The other pairs, with the result as the third character. The first two
/// can be in any order.
constexpr std::u32string_view kPairs[] = {
    U"++#", U"AA@", U"((["  , U"//\\", U"))]", U"(-{", U")-}", U"/^|", U"!!¡", U"C/¢", U"C|¢", U"L-£", U"L=£",
    U"Y-¥", U"Y=¥",  U"SO§", U"S!§",   U"XO¤", U"CO©", U"A_ª", U"<<«", U"0^°", U"+-±", U"1^¹", U"2^²", U"3^³",
    U"/Uµ", U"P!¶",  U".^·", U"O_º",   U">>»", U"14¼", U"12½", U"34¾", U"??¿", U"AEÆ", U"aeæ", U"OEŒ", U"oeœ",
    U"ssß", U"C=€",  U"E=€", U"RO®",   U"-,¬", U"D-Ð", U"d-ð", U"THÞ", U"thþ", U"xx×", U"-:÷",
};

/// Return a small ASCII letter as a capital letter.
constexpr char32_t capital(char32_t c) { return c >= U'a' && c <= U'z' ? c - 32 : c; }

/// Return the value of a hexadecimal digit, or -1.
constexpr int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

/// The number that the codes use for each function key, F1 to F20. F1 to F5
/// do a function in the terminal and send nothing.
constexpr int kFunctionNumbers[] = {0, 0, 0, 0, 0, 17, 18, 19, 20, 21, 23, 24, 25, 26, 28, 29, 31, 32, 33, 34};

/// Return the place of a key in a group of keys.
/// @return No value if the key is not in the group.
constexpr std::optional<int> index_in(Key key, Key first, Key last) {
  return key >= first && key <= last ? std::optional(static_cast<int>(key) - static_cast<int>(first)) : std::nullopt;
}

}  // namespace

// ---------------------------------------------------------------------------
// Characters

char32_t vt_decode(VtEncoding encoding, std::uint8_t byte) {
  if (byte < 0x80) {
    return byte;
  }
  switch (encoding) {
    case VtEncoding::DecMultinational: return decode_with(kDecMultinational, byte);
    case VtEncoding::Latin1: return byte;
    case VtEncoding::Latin9: return decode_with(kLatin9, byte);
    default: return kUnknown;
  }
}

std::optional<Bytes> vt_encode(VtEncoding encoding, char32_t character) {
  if (character < 0x80) {
    return Bytes{static_cast<std::uint8_t>(character)};
  }
  if (encoding == VtEncoding::Utf8) {
    std::string text;
    append_utf8(text, character);
    return Bytes(text.begin(), text.end());
  }
  // The user types one character at a time, thus a search is fast enough.
  for (int code = 0xa0; code <= 0xff && character != kUnknown; ++code) {
    if (vt_decode(encoding, static_cast<std::uint8_t>(code)) == character) {
      return Bytes{static_cast<std::uint8_t>(code)};
    }
  }
  return std::nullopt;
}

std::optional<char32_t> vt_control(char32_t character) {
  character = capital(character);
  if (character >= U'@' && character <= U'_') {
    return character - U'@';
  }
  // The keys with digits and signs of table 3-5.
  constexpr std::pair<char32_t, char32_t> kOthers[] = {
      {U' ', 0x00}, {U'2', 0x00}, {U'3', 0x1b}, {U'4', 0x1c}, {U'/', 0x1c}, {U'5', 0x1d},
      {U'6', 0x1e}, {U'~', 0x1e}, {U'7', 0x1f}, {U'?', 0x1f}, {U'8', 0x7f},
  };
  const auto found = std::ranges::find(kOthers, character, &std::pair<char32_t, char32_t>::first);
  return found == std::end(kOthers) ? std::nullopt : std::optional(found->second);
}

std::optional<char32_t> VtCompose::find(char32_t first, char32_t second) {
  for (const Accent& accent : kAccents) {
    if (first != accent.key && second != accent.key) {
      continue;
    }
    const char32_t letter = first == accent.key ? second : first;
    for (std::size_t i = 0; i < accent.pairs.size(); i += 2) {
      if (accent.pairs[i] == letter) {
        return accent.pairs[i + 1];
      }
    }
  }
  // An exact pair is better than one with different capital letters: ae is
  // æ and not Æ.
  const auto is_pair = [&](std::u32string_view pair, auto change) {
    return (pair[0] == change(first) && pair[1] == change(second)) ||
           (pair[0] == change(second) && pair[1] == change(first));
  };
  for (const std::u32string_view pair : kPairs) {
    if (is_pair(pair, [](char32_t c) { return c; })) {
      return pair[2];
    }
  }
  for (const std::u32string_view pair : kPairs) {
    if (is_pair(pair, capital)) {
      return pair[2];
    }
  }
  return std::nullopt;
}

std::optional<char32_t> VtCompose::type(char32_t character) {
  if (state_ == State::First) {
    first_ = character;
    state_ = State::Second;
    return std::nullopt;
  }
  state_ = State::Off;
  return find(first_, character).value_or(0);
}

// ---------------------------------------------------------------------------
// The keys that the host defines

void VtUserKeys::load(std::string_view definitions, bool clear_all, bool lock) {
  if (locked_) {
    return;
  }
  if (clear_all) {
    clear();
  }
  while (!definitions.empty()) {
    const std::size_t end = std::min(definitions.find(';'), definitions.size());
    if (!load_item(definitions.substr(0, end))) {
      break;
    }
    definitions.remove_prefix(std::min(end + 1, definitions.size()));
  }
  locked_ = lock;
}

/// Load the text of one key.
/// @param item  The number of the key, a slash and the hexadecimal digits.
/// @return False if the item has an error. Then the load stops.
bool VtUserKeys::load_item(std::string_view item) {
  const std::size_t slash = item.find('/');
  if (slash == std::string_view::npos || slash == 0 || slash > 2) {
    return item.empty();
  }
  int number = 0;
  for (const char c : item.substr(0, slash)) {
    if (c < '0' || c > '9') {
      return false;
    }
    number = number * 10 + c - '0';
  }
  const auto found = std::ranges::find(kFunctionNumbers, number);
  if (number == 0 || found == std::end(kFunctionNumbers)) {
    return false;
  }
  Bytes& text = texts_[static_cast<std::size_t>(found - std::begin(kFunctionNumbers))];
  text.clear();

  const std::string_view digits = item.substr(slash + 1);
  std::size_t used = digits.size() / 2;
  for (const Bytes& other : texts_) {
    used += other.size();
  }
  if (digits.size() % 2 != 0 || used > kCapacity) {
    return false;
  }
  Bytes value;
  for (std::size_t i = 0; i < digits.size(); i += 2) {
    const int high = hex_digit(digits[i]), low = hex_digit(digits[i + 1]);
    if (high < 0 || low < 0) {
      return false;
    }
    value.push_back(static_cast<std::uint8_t>(high * 16 + low));
  }
  text = std::move(value);
  return true;
}

// ---------------------------------------------------------------------------
// The codes of the keys

/// Return a control sequence.
/// @param introducer  The character after ESC in the 7-bit form.
/// @param rest        The characters after the introducer.
Bytes VtKeyboard::control(char introducer, std::string_view rest) const {
  Bytes out;
  if (modes.eight_bit_controls && modes.level == Level::Vt200) {
    out.push_back(static_cast<std::uint8_t>(introducer + 0x40));
  } else {
    out = {kEscape, static_cast<std::uint8_t>(introducer)};
  }
  out.insert(out.end(), rest.begin(), rest.end());
  return out;
}

Bytes VtKeyboard::cursor_key(char letter) const {
  if (modes.level == Level::Vt52) {
    return {kEscape, static_cast<std::uint8_t>(letter)};
  }
  return control(modes.application_cursor ? 'O' : '[', {&letter, 1});
}

/// Return the bytes of a key on the numeric keypad.
/// @param numeric  The character in the numeric mode.
/// @param letter   The last character of the code in the application mode.
Bytes VtKeyboard::keypad_key(char numeric, char letter) const {
  if (!modes.application_keypad) {
    return numeric == '\r' ? return_key() : Bytes{static_cast<std::uint8_t>(numeric)};
  }
  if (modes.level == Level::Vt52) {
    return {kEscape, '?', static_cast<std::uint8_t>(letter)};
  }
  return control('O', {&letter, 1});
}

/// Return the bytes of a key that only a VT200 keyboard has.
/// @param number  The number before the tilde.
Bytes VtKeyboard::editing_key(int number) const {
  return modes.level == Level::Vt200 && number != 0 ? control('[', std::to_string(number) + "~") : Bytes{};
}

/// Return the bytes of a function key.
/// @param number  The number of the key, 1 to 20.
Bytes VtKeyboard::function_key(int number) const {
  if (modes.level == Level::Vt200) {
    return editing_key(kFunctionNumbers[number - 1]);
  }
  // On a VT100, these three keys send a control character.
  switch (number) {
    case 11: return {kEscape};
    case 12: return {0x08};
    case 13: return {0x0a};
    default: return {};
  }
}

Bytes VtKeyboard::return_key() const { return modes.new_line ? Bytes{0x0d, 0x0a} : Bytes{0x0d}; }

Bytes VtKeyboard::key(Key key) const {
  if (const auto index = index_in(key, Key::F1, Key::F20)) {
    return function_key(*index + 1);
  }
  if (const auto index = index_in(key, Key::UserF1, Key::UserF20)) {
    return modes.level == Level::Vt200 ? user_keys.text(*index + 1) : Bytes{};
  }
  if (const auto index = index_in(key, Key::Keypad0, Key::Keypad9)) {
    return keypad_key(static_cast<char>('0' + *index), static_cast<char>('p' + *index));
  }
  if (const auto index = index_in(key, Key::KeypadPf1, Key::KeypadPf4)) {
    const char letter = static_cast<char>('P' + *index);
    return modes.level == Level::Vt52 ? Bytes{kEscape, static_cast<std::uint8_t>(letter)} : control('O', {&letter, 1});
  }
  switch (key) {
    case Key::Enter: return return_key();
    case Key::NewLine: return {0x0a};
    case Key::Tab: return {0x09};
    case Key::Escape: return {kEscape};
    case Key::Backspace: return {static_cast<std::uint8_t>(modes.backspace_is_delete ? 0x7f : 0x08)};
    // A VT220 sends HT here. Programs of today know the code of the VT510.
    case Key::BackTab: return modes.level == Level::Vt200 ? control('[', "Z") : Bytes{0x09};
    case Key::Up: return cursor_key('A');
    case Key::Down: return cursor_key('B');
    case Key::Right: return cursor_key('C');
    case Key::Left: return cursor_key('D');
    case Key::KeypadMinus: return keypad_key('-', 'm');
    case Key::KeypadComma: return keypad_key(',', 'l');
    case Key::KeypadPeriod: return keypad_key('.', 'n');
    case Key::KeypadEnter: return keypad_key('\r', 'M');
    case Key::Find: return editing_key(1);
    case Key::Insert: return editing_key(2);
    case Key::Delete: return editing_key(3);
    case Key::Select: return editing_key(4);
    case Key::PreviousScreen: return editing_key(5);
    case Key::NextScreen: return editing_key(6);
    case Key::Help: return function_key(15);
    default: return {};
  }
}

}  // namespace openpcomm
