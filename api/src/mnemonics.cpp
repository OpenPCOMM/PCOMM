// SPDX-License-Identifier: AGPL-3.0-only
// The names are from the public manual of the emulator programming
// interfaces.
#include "openpcomm/mnemonics.h"

#include <algorithm>

#include "openpcomm/api_types.h"

namespace openpcomm {

namespace {

/// A name without its escape characters, and the key.
struct Mnemonic {
  std::string_view name;
  std::uint32_t code;
  std::uint32_t vt_code = 0;  ///< The code in a VT session, if it is different.
};

constexpr Mnemonic kMnemonics[] = {
    {"B", api_key(Key::BackTab)},
    {"C", api_key(Key::Clear)},
    {"D", api_key(Key::Delete)},
    {"E", api_key(Key::Enter)},
    {"F", api_key(Key::EraseEndOfField)},
    {"H", api_key(Key::Help)},
    {"I", api_key(Key::Insert)},
    {"J", api_command(ApiCommand::Jump)},
    {"L", api_key(Key::Left)},
    {"N", api_key(Key::NewLine)},
    {"O", U' '},
    {"P", api_command(ApiCommand::PrintScreen)},
    {"R", api_key(Key::Reset)},
    {"T", api_key(Key::Tab)},
    {"U", api_key(Key::Up)},
    {"V", api_key(Key::Down)},
    {"Z", api_key(Key::Right)},
    {"0", api_key(Key::Home)},
    {"1", api_key(Key::Pf1), api_key(Key::F1)},
    {"2", api_key(Key::Pf2), api_key(Key::F2)},
    {"3", api_key(Key::Pf3), api_key(Key::F3)},
    {"4", api_key(Key::Pf4), api_key(Key::F4)},
    {"5", api_key(Key::Pf5), api_key(Key::F5)},
    {"6", api_key(Key::Pf6), api_key(Key::F6)},
    {"7", api_key(Key::Pf7), api_key(Key::F7)},
    {"8", api_key(Key::Pf8), api_key(Key::F8)},
    {"9", api_key(Key::Pf9), api_key(Key::F9)},
    {"a", api_key(Key::Pf10), api_key(Key::F10)},
    {"b", api_key(Key::Pf11), api_key(Key::F11)},
    {"c", api_key(Key::Pf12), api_key(Key::F12)},
    {"d", api_key(Key::Pf13), api_key(Key::F13)},
    {"e", api_key(Key::Pf14), api_key(Key::F14)},
    {"f", api_key(Key::Pf15), api_key(Key::F15)},
    {"g", api_key(Key::Pf16), api_key(Key::F16)},
    {"h", api_key(Key::Pf17), api_key(Key::F17)},
    {"i", api_key(Key::Pf18), api_key(Key::F18)},
    {"j", api_key(Key::Pf19), api_key(Key::F19)},
    {"k", api_key(Key::Pf20), api_key(Key::F20)},
    {"l", api_key(Key::Pf21)},
    {"m", api_key(Key::Pf22)},
    {"n", api_key(Key::Pf23)},
    {"o", api_key(Key::Pf24)},
    {"q", api_key(Key::EndOfField)},
    // Page Up shows the rows before. This is Roll Down on a 5250 keyboard.
    {"u", api_key(Key::RollDown)},
    {"v", api_key(Key::RollUp)},
    {"x", api_key(Key::Pa1)},
    {"y", api_key(Key::Pa2)},
    {"z", api_key(Key::Pa3)},
    {"<", api_key(Key::Backspace)},
    {"AC", api_key(Key::TestRequest)},
    {"AD", api_key(Key::DeleteWord)},
    {"AE", api_key(Key::FieldExit)},
    {"AF", api_key(Key::EraseInput)},
    {"AH", api_key(Key::SysReq)},
    {"AI", api_key(Key::Insert)},
    {"AJ", api_key(Key::CursorSelect)},
    {"AL", api_key(Key::FastLeft)},
    {"AQ", api_key(Key::Attention)},
    {"AR", api_key(Key::Reset)},
    {"AT", api_command(ApiCommand::PrintScreen)},
    {"AU", api_key(Key::FastUp)},
    {"AV", api_key(Key::FastDown)},
    {"AZ", api_key(Key::FastRight)},
    {"At", api_command(ApiCommand::PrintScreen)},
    {"Au", api_key(Key::RollUp)},
    {"Av", api_key(Key::RollDown)},
    {"Ay", api_key(Key::NextWord)},
    {"Az", api_key(Key::PreviousWord)},
    {"A-", api_key(Key::FieldMinus)},
    {"A+", api_key(Key::FieldPlus)},
    {"A<", api_key(Key::Backspace)},
    {"SE", api_key(Key::Print)},
    {"Sx", api_key(Key::Duplicate)},
    {"Sy", api_key(Key::FieldMark)},
    {"M0", api_key(Key::Keypad0)},
    {"M1", api_key(Key::Keypad1)},
    {"M2", api_key(Key::Keypad2)},
    {"M3", api_key(Key::Keypad3)},
    {"M4", api_key(Key::Keypad4)},
    {"M5", api_key(Key::Keypad5)},
    {"M6", api_key(Key::Keypad6)},
    {"M7", api_key(Key::Keypad7)},
    {"M8", api_key(Key::Keypad8)},
    {"M9", api_key(Key::Keypad9)},
    {"M-", api_key(Key::KeypadMinus)},
    {"M,", api_key(Key::KeypadComma)},
    {"M.", api_key(Key::KeypadPeriod)},
    {"Me", api_key(Key::KeypadEnter)},
    {"Mf", api_key(Key::Find)},
    {"Mi", api_key(Key::Insert)},
    {"Mr", api_key(Key::Delete)},
    {"Ms", api_key(Key::Select)},
    {"Mp", api_key(Key::PreviousScreen)},
    {"Mn", api_key(Key::NextScreen)},
    {"Ma", api_key(Key::KeypadPf1)},
    {"Mb", api_key(Key::KeypadPf2)},
    {"Mc", api_key(Key::KeypadPf3)},
    {"Md", api_key(Key::KeypadPf4)},
    {"Mh", api_key(Key::HoldScreen)},
    {"M ", 0x00},
    {"Mu", 0x1b},
    {"Mv", 0x1c},
    {"Mw", 0x1d},
    {"Mx", 0x1e},
    {"My", 0x1f},
    {"Mz", 0x7f},
    {"QA", api_key(Key::UserF6)},
    {"QB", api_key(Key::UserF7)},
    {"QC", api_key(Key::UserF8)},
    {"QD", api_key(Key::UserF9)},
    {"QE", api_key(Key::UserF10)},
    {"QF", api_key(Key::UserF11)},
    {"QG", api_key(Key::UserF12)},
    {"QH", api_key(Key::UserF13)},
    {"QI", api_key(Key::UserF14)},
    {"QJ", api_key(Key::UserF15)},
    {"QK", api_key(Key::UserF16)},
    {"QL", api_key(Key::UserF17)},
    {"QM", api_key(Key::UserF18)},
    {"QN", api_key(Key::UserF19)},
    {"Q0", api_key(Key::UserF20)},
    {"Qa", api_key(Key::BackTab)},
    {"Qr", api_key(Key::Clear)},
    {"Qs", api_key(Key::EditMode)},
};

/// Return the code of a name.
/// @param name  The name without escape characters.
std::optional<std::uint32_t> code_of(std::string_view name, bool vt) {
  // These names are the 26 control characters.
  if (name.size() == 2 && name[0] == 'M' && name[1] >= 'A' && name[1] <= 'Z') {
    return static_cast<std::uint32_t>(name[1] - 'A' + 1);
  }
  const auto found = std::ranges::find(kMnemonics, name, &Mnemonic::name);
  if (found == std::end(kMnemonics)) {
    return std::nullopt;
  }
  return vt && found->vt_code != 0 ? found->vt_code : found->code;
}

/// Return true if a name needs a second part.
bool is_prefix(char name) { return name == 'A' || name == 'S' || name == 'M' || name == 'Q' || name == 'X'; }

/// Change a byte to a character.
char32_t character_of(char byte, const PcCodePage& page) {
  return page.to_unicode(static_cast<std::uint8_t>(byte));
}

}  // namespace

std::optional<std::vector<std::uint32_t>> parse_mnemonics(std::string_view text, char escape, const PcCodePage& page,
                                                          bool vt) {
  std::vector<std::uint32_t> out;
  for (std::size_t at = 0; at < text.size(); ++at) {
    if (text[at] != escape) {
      out.push_back(character_of(text[at], page));
      continue;
    }
    if (++at == text.size()) {
      return std::nullopt;
    }
    if (text[at] == escape) {
      out.push_back(character_of(escape, page));
      continue;
    }
    std::string name(1, text[at]);
    if (is_prefix(text[at])) {
      if (at + 2 >= text.size() || text[at + 1] != escape) {
        return std::nullopt;
      }
      name += text[at += 2];
    }
    const auto code = code_of(name, vt);
    if (!code) {
      return std::nullopt;
    }
    out.push_back(*code);
  }
  return out;
}

std::string mnemonic_of(std::uint32_t code, char escape, const PcCodePage& page) {
  std::string name;
  if ((code & (kApiKey | kApiCommand)) == 0 && code >= 0x20 && code != 0x7f) {
    Bytes byte;
    page.append(byte, code);
    const auto character = static_cast<char>(byte.front());
    return character == escape ? std::string(2, escape) : std::string(1, character);
  }
  if (code >= 1 && code <= 26) {
    name = {'M', static_cast<char>('A' + code - 1)};
  } else {
    const auto found = std::ranges::find_if(kMnemonics, [code](const Mnemonic& item) {
      return item.code == code || (item.vt_code != 0 && item.vt_code == code);
    });
    if (found == std::end(kMnemonics)) {
      return {};
    }
    name = found->name;
  }
  std::string out;
  for (const char c : name) {
    out += escape;
    out += c;
  }
  return out;
}

}  // namespace openpcomm
