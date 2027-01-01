// SPDX-License-Identifier: AGPL-3.0-only
// The functions of EHLLAPI that read and write the screen.
#include <algorithm>
#include <array>

#include "hllapi_data.h"
#include "openpcomm/oia.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

using namespace hllapi_code;

namespace {

/// Return true if a position, from 1, is on the screen.
bool is_on_screen(const ApiView& view, int position) { return position >= 1 && position <= view.size(); }

/// Return a color of the 3270 as a color of a PC.
/// @param bright  True for the bright form.
std::uint8_t pc_color(std::uint8_t color, bool bright) {
  // The colors from 0 to 15: neutral, blue, red, pink, green, turquoise,
  // yellow, white, black, deep blue, orange, purple, pale green, pale
  // turquoise, grey and bright white.
  static constexpr std::array<std::uint8_t, 16> kColors = {7, 9, 12, 13, 10, 11, 14, 15, 0, 1, 6, 5, 2, 3, 8, 15};
  const std::uint8_t out = kColors[color & 15];
  return bright && out != 0 ? out | 8 : out;
}

/// Change an ASCII character to the code of the character buffer of a 3270
/// control unit, which programs expect for the information area.
char buffer_code(char c) {
  // The codes from X'00' to X'35', without the letters and the accents.
  static constexpr std::string_view kSigns = {"\0\0\0\0\0\0\0\0><[])(}{ ='\"/\\|\0?!$\0\0\0\0\0" "0123456789\0\0#@%_&-.,:+", 54};
  const auto letter = [](int first, int offset) { return static_cast<char>(first + offset); };
  if (c >= 'a' && c <= 'z') {
    return letter(0x80, c - 'a');
  }
  if (c >= 'A' && c <= 'Z') {
    return letter(0xa0, c - 'A');
  }
  constexpr char kBlank = 0x10;
  const std::size_t found = c == '\0' ? std::string_view::npos : kSigns.find(c);
  return found == std::string_view::npos ? kBlank : static_cast<char>(found);
}

}  // namespace

/// Return the character of a cell for the program.
char Hllapi::byte_of(const ApiCell& cell) const {
  using Attributes = HllapiOptions::Attributes;
  if (cell.is(ApiCell::kIsAttribute)) {
    return options_.attributes == Attributes::Code   ? static_cast<char>(cell.attribute)
           : options_.attributes == Attributes::Null ? '\0'
                                                     : ' ';
  }
  if (cell.is(ApiCell::kHidden) && !options_.show_hidden) {
    return '\0';
  }
  const char unknown = options_.blank || options_.extended ? ' ' : '\0';
  if (cell.character < 0x20) {
    return unknown;
  }
  Bytes out;
  system_.code_page().append(out, cell.character);
  const char byte = static_cast<char>(out.front());
  return byte == '?' && cell.character != U'?' ? unknown : byte;
}

/// Return the extended attribute byte of a cell.
std::uint8_t Hllapi::extended_of(const ApiView& view, const ApiCell& cell) const {
  if (options_.translate) {
    std::uint8_t text = pc_color(cell.foreground, cell.is(ApiCell::kBright));
    std::uint8_t back = cell.background == 0 ? 0 : pc_color(cell.background, false);
    if (cell.is(ApiCell::kReverse)) {
      std::swap(text, back);
    }
    return static_cast<std::uint8_t>((back & 7) << 4 | text);
  }
  const auto bit = [&cell](std::uint8_t look, int value) { return cell.is(look) ? value : 0; };
  switch (view.keyboard) {
    case KeyboardType::Keyboard5250:
      return static_cast<std::uint8_t>(bit(ApiCell::kReverse, 0x80) | bit(ApiCell::kUnderline, 0x40) |
                                       bit(ApiCell::kBlink, 0x20) | bit(ApiCell::kSeparator, 0x10));
    case KeyboardType::KeyboardVt:
      return static_cast<std::uint8_t>(bit(ApiCell::kBright, 0x08) | bit(ApiCell::kUnderline, 0x04) |
                                       bit(ApiCell::kBlink, 0x02) | bit(ApiCell::kReverse, 0x01));
    default: break;
  }
  const int highlight = cell.is(ApiCell::kUnderline) ? 0xc0 : cell.is(ApiCell::kReverse) ? 0x80 : bit(ApiCell::kBlink, 0x40);
  const int color = cell.has_color && cell.foreground < 8 ? cell.foreground << 3 : 0;
  return static_cast<std::uint8_t>(highlight | color);
}

/// Copy positions to the program. With the option EAB, an attribute comes
/// after each character.
/// @param start  The first position, from 0. The copy continues at the start
///               of the screen.
/// @param count  The number of positions.
/// @param out    The string of the program.
/// @param space  Its size in bytes.
/// @return The number of bytes.
int Hllapi::copy(const ApiView& view, int start, int count, char* out, int space) const {
  const int width = options_.extended ? 2 : 1;
  count = std::min(count, space / width);
  for (int i = 0; i < count; ++i) {
    const ApiCell& cell = view.cells[static_cast<std::size_t>((start + i) % view.size())];
    *out++ = byte_of(cell);
    if (options_.extended) {
      *out++ = static_cast<char>(extended_of(view, cell));
    }
  }
  return count * width;
}

int Hllapi::copy_screen(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  const int width = options_.extended ? 2 : 1;
  call.length = copy(view, 0, view.size(), call.data, view.size() * width);
  return state_of(view);
}

int Hllapi::copy_screen_part(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  const int count = call.length / (options_.extended ? 2 : 1);
  if (count < 1 || call.position + count - 1 > view.size()) {
    return kParameter;
  }
  copy(view, call.position - 1, count, call.data, call.length);
  return state_of(view);
}

int Hllapi::copy_field(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  if (call.length < 1) {
    return kParameter;
  }
  const int index = view.field_at(call.position - 1);
  if (index < 0) {
    return kNotFound;
  }
  const ApiField& field = view.fields[static_cast<std::size_t>(index)];
  const int size = field.length * (options_.extended ? 2 : 1);
  const int space = call.length;
  call.length = copy(view, field.start, field.length, call.data, space);
  return space < size ? kTruncated : kOk;
}

int Hllapi::query_cursor(Call& call) {
  ApiView view;
  const int code = look(view);
  if (code == kOk) {
    call.length = view.cursor + 1;
  }
  return code;
}

/// Find a text in some positions.
/// @param wanted  The text in the code page of the program.
/// @param first   The first position, from 0.
/// @param count   The number of positions. They can continue at the start of
///                the screen.
/// @param from    With SRCHFROM, the offset of the start or of the end of the
///                search in these positions.
/// @param length  Gets the position, from 1, or 0.
/// @return The return code.
int Hllapi::search(const ApiView& view, std::string_view wanted, int first, int count, int from, int& length) const {
  std::string all;
  for (int i = 0; i < count; ++i) {
    const ApiCell& cell = view.cells[static_cast<std::size_t>((first + i) % view.size())];
    // Attributes and empty positions are blanks for each option.
    all += cell.character < 0x20 ? ' ' : byte_of(cell);
  }
  const std::size_t start = options_.search_from ? static_cast<std::size_t>(from) : 0;
  const std::size_t found = options_.search_back ? all.rfind(wanted) : all.find(wanted, start);
  if (found == std::string::npos || found < start) {
    length = 0;
    return kNotFound;
  }
  length = (first + static_cast<int>(found)) % view.size() + 1;
  return kOk;
}

int Hllapi::search_screen(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  const auto text = text_of(call);
  if (!text) {
    return kParameter;
  }
  if (options_.search_from && !is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  return search(view, *text, 0, view.size(), call.position - 1, call.length);
}

int Hllapi::search_field(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  const auto text = text_of(call);
  if (!text) {
    return kParameter;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  const int index = view.field_at(call.position - 1);
  if (index < 0) {
    call.length = 0;
    return kNotFound;
  }
  const ApiField& field = view.fields[static_cast<std::size_t>(index)];
  // The position of the attribute is before the field.
  const int offset = (call.position - 1 - field.start + view.size()) % view.size();
  return search(view, *text, field.start, field.length, offset < field.length ? offset : 0, call.length);
}

/// Find a field from the position of a different one.
/// @param which     One or two characters: blank or T, P, N, NP, NU, PP, PU.
/// @param position  A position in the first field, from 1.
/// @param found     Gets the index.
int Hllapi::find_field(const ApiView& view, const char* which, int position, int& found) const {
  if (!is_on_screen(view, position)) {
    return kBadPosition;
  }
  const char direction = which[0], type = which[1];
  const bool any = type != 'P' && type != 'U';
  if (direction != ' ' && direction != '\0' && direction != 'T' && direction != 'N' && direction != 'P') {
    return kParameter;
  }
  const int start = view.field_at(position - 1);
  if (start < 0) {
    return kNotFound;
  }
  found = start;
  if (direction != 'N' && direction != 'P') {
    return kOk;
  }
  const int count = static_cast<int>(view.fields.size());
  const int step = direction == 'N' ? 1 : count - 1;
  for (int i = 1; i < count; ++i) {
    const int index = (start + i * step) % count;
    const ApiField& field = view.fields[static_cast<std::size_t>(index)];
    if (any || field.is_protected == (type == 'P')) {
      found = index;
      return kOk;
    }
  }
  return kNotFound;
}

int Hllapi::find_field_position(Call& call) {
  ApiView view;
  int index = 0;
  int code = look(view);
  code = code == kOk ? find_field(view, call.data, call.position, index) : code;
  call.length = 0;
  if (code != kOk) {
    return code;
  }
  const ApiField& field = view.fields[static_cast<std::size_t>(index)];
  if (field.length == 0) {
    return kNoLength;
  }
  call.length = field.start + 1;
  return kOk;
}

int Hllapi::find_field_length(Call& call) {
  ApiView view;
  int index = 0;
  int code = look(view);
  code = code == kOk ? find_field(view, call.data, call.position, index) : code;
  call.length = code == kOk ? view.fields[static_cast<std::size_t>(index)].length : 0;
  return code == kOk && call.length == 0 ? static_cast<int>(kNoLength) : code;
}

int Hllapi::query_attribute(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  const int index = view.field_at(call.position - 1);
  call.length = index < 0 ? 0 : view.fields[static_cast<std::size_t>(index)].attribute;
  return index < 0 ? kNotFound : kOk;
}

int Hllapi::query_more_attributes(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  if (view.keyboard != KeyboardType::Keyboard5250) {
    return kNotSupported;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  if (view.field_at(call.position - 1) < 0) {
    return kNotFound;
  }
  // This emulator has no text from right to left.
  call.data[6] = 'L';
  call.data[7] = 'L';
  return kOk;
}

/// Write text at a position.
/// @param position  The position, from 1.
/// @param text      The text in the code page of the program.
/// @param count     The largest number of characters.
int Hllapi::press_text(char session, int position, std::string_view text, int count) {
  // With the option PUTEAB, an attribute comes after each character. The
  // host selects the colors, thus it has no function.
  const std::size_t step = options_.extended && options_.put_extended ? 2 : 1;
  std::string out;
  int written = 0;
  for (std::size_t at = 0; at < text.size() && written < count; at += step, ++written) {
    append_utf8(out, system_.code_page().to_unicode(static_cast<std::uint8_t>(text[at])));
  }
  const ApiReply reply = client_.send(ApiOperation::Write, session, position - 1, 0, 0, out);
  if (reply.result != ApiResult::Ok) {
    return hllapi_code_of(reply.result);
  }
  return static_cast<std::size_t>(written) * step < text.size() ? kTruncated : kOk;
}

int Hllapi::write_screen(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  const auto text = text_of(call);
  if (!text) {
    return kParameter;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  return press_text(connected_, call.position, *text, view.size() - call.position + 1);
}

int Hllapi::write_field(Call& call) {
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  const auto text = text_of(call);
  if (!text) {
    return kParameter;
  }
  if (!is_on_screen(view, call.position)) {
    return kBadPosition;
  }
  const int index = view.field_at(call.position - 1);
  if (index < 0) {
    return kNotFound;
  }
  const ApiField& field = view.fields[static_cast<std::size_t>(index)];
  return field.is_protected ? static_cast<int>(kInhibited) : press_text(connected_, field.start + 1, *text, field.length);
}

// ---------------------------------------------------------------------------
// The operator information area

int Hllapi::copy_area(Call& call) {
  const int size = enhanced() ? 104 : 103;
  ApiView view;
  if (const int code = look(view); code != kOk) {
    return code;
  }
  if (call.length < size) {
    return kParameter;
  }
  Data data(call.data, enhanced());
  data.clear({1, 1}, static_cast<std::size_t>(size));
  const bool is_5250 = view.keyboard == KeyboardType::Keyboard5250, is_vt = view.keyboard == KeyboardType::KeyboardVt;
  data.set_letter({1, 1}, is_5250 ? 9 : is_vt ? 5 : 1);
  // The text of the information area. The letter of the session and X'20' are
  // in column 7.
  constexpr std::size_t kImage = 80, kLetter = 6, kInhibited = 7;
  const std::string text = oia_text(view.info, view.keyboard);
  std::string image = text.substr(0, kLetter) + connected_ + '0' + text.substr(kInhibited);
  image.resize(kImage, ' ');
  std::ranges::transform(image, image.begin(), buffer_code);
  data.set_text({2, 2}, image, kImage);

  // The groups of bits start at byte 82. Bit 0 is the bit at the left.
  const auto set = [&](int group, int bit, bool on) {
    const HllapiPlace place{81 + group, 81 + group};
    data.set_letter(place, static_cast<char>(data.letter(place) | (on ? 0x80 >> bit : 0)));
  };
  using Owner = OperatorInfo::Owner;
  const OperatorInfo& info = view.info;
  const bool online = info.inhibit != Inhibit::NotConnected;
  if (is_vt) {
    set(1, 5, online);
  } else if (is_5250) {
    set(1, 3, online);
    set(1, 5, online);
  } else {
    set(1, 2, info.owner == Owner::ControlPoint);
    set(1, 3, info.owner == Owner::Application || info.owner == Owner::Text);
    set(1, 4, online && info.owner == Owner::None);
    set(1, 5, online);
  }
  const int field = view.field_at(view.cursor);
  const bool numeric = field >= 0 && view.fields[static_cast<std::size_t>(field)].numeric;
  set(2, 3, true);      // Alphanumeric characters.
  set(3, 1, numeric);
  set(7, 0, info.insert);
  set(8, 3, !online);   // Communications check.
  set(9, 0, view.transferring);
  set(9, 1, info.inhibit == Inhibit::Wait);
  set(9, 3, info.inhibit == Inhibit::NotSupported);
  set(9, 4, info.inhibit == Inhibit::FieldFull);
  set(10, 4, info.inhibit == Inhibit::ProtectedField);
  set(10, 5, is_5250 && info.inhibit == Inhibit::OperatorError);
  set(10, 3, !is_5250 && info.inhibit == Inhibit::NumericOnly);
  set(11, 2, info.inhibit == Inhibit::System);
  set(16, 0, !online);
  set(16, 7, is_5250 && info.message_waiting);
  return state_of(view);
}

}  // namespace openpcomm
