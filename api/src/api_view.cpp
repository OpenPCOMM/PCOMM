// SPDX-License-Identifier: AGPL-3.0-only
// The picture of a session for programs.
#include <algorithm>
#include <array>

#include "openpcomm/screen3270.h"
#include "openpcomm/screen5250.h"
#include "openpcomm/session_service.h"

namespace openpcomm {

namespace {

/// Return the number from 0 to 15 of a color.
std::uint8_t color_number(Color color) {
  const auto value = static_cast<std::uint32_t>(color);
  if (value < 16) {
    return static_cast<std::uint8_t>(value);
  }
  switch (color) {
    case Color::InputNormal: return static_cast<std::uint8_t>(Color::Green);
    case Color::InputIntense: return static_cast<std::uint8_t>(Color::Red);
    case Color::ProtectedNormal: return static_cast<std::uint8_t>(Color::Blue);
    case Color::ProtectedIntense: return static_cast<std::uint8_t>(Color::White);
    default: break;
  }
  // A VT host selected this color. Find the nearest one that has a number.
  static constexpr std::array<std::uint32_t, 16> kPalette = {
      0x000000, 0x0000ff, 0xff0000, 0xff00ff, 0x00ff00, 0x00ffff, 0xffff00, 0xffffff,
      0x000000, 0x0000a0, 0xffa500, 0x800080, 0x98fb98, 0xafeeee, 0x808080, 0xffffff};
  const auto distance = [value](std::uint32_t other) {
    int sum = 0;
    for (const int shift : {0, 8, 16}) {
      const int difference = static_cast<int>(value >> shift & 0xff) - static_cast<int>(other >> shift & 0xff);
      sum += difference * difference;
    }
    return sum;
  };
  const auto best = std::ranges::min_element(kPalette.begin() + 1, kPalette.end(), {}, distance);
  return static_cast<std::uint8_t>(best - kPalette.begin());
}

/// Return true if the code of a 5250 cell is an attribute.
bool is_attribute5250(std::uint8_t code) { return (code & 0xe0) == 0x20; }

/// Add the attributes and the fields of a 3270 screen.
void add_fields(ApiView& view, const Screen3270& screen) {
  for (int position = 0; position < screen.size(); ++position) {
    if (!screen.is_attribute(position)) {
      continue;
    }
    const FieldAttribute bits{screen.field_attribute(position)};
    ApiCell& cell = view.cells[position];
    cell.look |= ApiCell::kIsAttribute;
    // The two high bits make a character of the code.
    cell.attribute = bits.bits | 0xc0;
    const int start = screen.next(position);
    // The field of the next position is a different one if this has no
    // characters.
    const auto field = screen.is_attribute(start) ? Field{start, 0} : screen.field_at(start).value_or(Field{start, 0});
    view.fields.push_back({start, field.length, cell.attribute, bits.is_protected(), bits.is_numeric(),
                           bits.is_hidden(), bits.is_intense(), bits.is_modified(), bits.is_detectable()});
  }
}

/// Return an input field of a 5250 screen.
ApiField input_field(const InputField5250& field) {
  constexpr int kDisplay = 0x40, kProtected = 0x20, kIntense = 0x10, kFlag = 0x80;
  const int shift = static_cast<int>(field.shift());
  const bool hidden = (field.attribute & 0x07) == 0x07;
  const bool bright = (field.attribute & 0x02) != 0 && !hidden;
  const auto attribute = static_cast<std::uint8_t>(kFlag | (hidden ? 0 : kDisplay) | (field.bypass() ? kProtected : 0) |
                                                   (bright ? kIntense : 0) | shift << 1 | (field.modified() ? 1 : 0));
  const bool numeric = field.shift() == Shift5250::SignedNumeric || shift == 2 || shift == 3 || shift == 5;
  return {field.start, field.length, attribute, field.bypass(), numeric, hidden, bright, field.modified(), field.pen()};
}

/// Add the attributes and the fields of a 5250 screen. The positions between
/// two attributes or input fields are a protected field.
void add_fields(ApiView& view, const Screen5250& screen) {
  const auto& inputs = screen.fields();
  for (int position = 0; position < screen.size(); ++position) {
    if (const std::uint8_t code = screen.cell(position).code; is_attribute5250(code)) {
      view.cells[position].look |= ApiCell::kIsAttribute;
      view.cells[position].attribute = code;
    }
  }
  if (inputs.empty()) {
    return;
  }
  constexpr std::uint8_t kProtectedField = 0xe0;  // It shows and has no type.
  int start = -1;  // The start of a protected field, or -1.
  const auto end_field = [&](int position) {
    if (start >= 0) {
      const std::uint8_t look = screen.attribute_before(start);
      const bool hidden = (look & 0x07) == 0x07;
      view.fields.push_back({start, position - start,
                             static_cast<std::uint8_t>(hidden ? kProtectedField & ~0x40 : kProtectedField), true, false, hidden});
      start = -1;
    }
  };
  for (int position = 0; position < screen.size();) {
    if (const int index = screen.find_field(position); index >= 0 && inputs[index].length > 0) {
      end_field(position);
      view.fields.push_back(input_field(inputs[index]));
      position = std::max(inputs[index].end(), position + 1);
      continue;
    }
    if (view.cells[position].is(ApiCell::kIsAttribute)) {
      end_field(position);
    } else if (start < 0) {
      start = position;
    }
    ++position;
  }
  end_field(screen.size());
}

/// Return the host code at a position, or 0.
std::uint8_t code_at(const FieldScreen* fields, int position) {
  if (const auto* display = dynamic_cast<const Screen3270*>(fields)) {
    return display->code(position);
  }
  const auto* other = dynamic_cast<const Screen5250*>(fields);
  return other == nullptr ? 0 : other->cell(position).code;
}

}  // namespace

ApiView make_view(ServiceSession& owner) {
  ApiView view;
  view.session = owner.describe();
  Session& session = owner.session();
  const Screen& screen = session.screen();
  view.session.rows = screen.rows();
  view.session.columns = screen.columns();
  view.keyboard = session.keyboard();
  view.info = session.info();
  view.cursor = screen.cursor();
  view.transferring = session.is_transferring();
  view.mark = owner.mark().value_or(view.mark);

  std::vector<DisplayCell> shown(static_cast<std::size_t>(screen.size()));
  screen.render(shown);
  view.cells.resize(shown.size());
  std::ranges::transform(shown, view.cells.begin(), [](const DisplayCell& in) {
    ApiCell out;
    out.character = in.attribute ? 0 : in.character;
    out.foreground = color_number(in.foreground);
    out.background = color_number(in.background);
    out.has_color = in.foreground < Color::InputNormal && in.foreground != Color::Neutral;
    const auto add = [&out](bool is, std::uint8_t bit) { out.look |= is ? bit : 0; };
    add(in.underline, ApiCell::kUnderline);
    add(in.blink, ApiCell::kBlink);
    add(in.reverse, ApiCell::kReverse);
    add(in.separator, ApiCell::kSeparator);
    add(in.intense || in.bold, ApiCell::kBright);
    add(in.wide, ApiCell::kWide);
    return out;
  });

  const FieldScreen* const fields = session.fields();
  if (const auto* display = dynamic_cast<const Screen3270*>(fields)) {
    add_fields(view, *display);
  } else if (const auto* other = dynamic_cast<const Screen5250*>(fields)) {
    add_fields(view, *other);
  }
  // An empty position is not a blank for a program.
  for (int position = 0; fields != nullptr && position < view.size(); ++position) {
    if (code_at(fields, position) == 0) {
      view.cells[position].character = 0;
    }
  }
  // A program can read the characters of a protected field that do not show,
  // because some hosts keep data in them. It cannot read what the user typed
  // in a field for a password.
  const CodePage* const page = CodePage::find(view.session.code_page);
  for (const ApiField& field : view.fields) {
    for (int i = 0; field.hidden && i < field.length; ++i) {
      const int position = (field.start + i) % view.size();
      ApiCell& cell = view.cells[position];
      cell.look |= ApiCell::kHidden;
      cell.character = field.is_protected && page != nullptr ? page->to_unicode(code_at(fields, position)) : 0;
    }
  }
  return view;
}

}  // namespace openpcomm
