// SPDX-License-Identifier: AGPL-3.0-only
// The picture of a session for programs.
#include <algorithm>
#include <array>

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
  if (fields == nullptr) {
    return view;
  }
  for (int position = 0; position < view.size(); ++position) {
    ApiCell& cell = view.cells[position];
    // An empty position is not a blank for a program.
    if (fields->code_at(position) == 0) {
      cell.character = 0;
    }
    if (const auto attribute = fields->shown_attribute(position)) {
      cell.look |= ApiCell::kIsAttribute;
      cell.attribute = *attribute;
    }
  }
  for (const ShownField& item : fields->shown_fields()) {
    view.fields.push_back({item.field.start, item.field.length, item.attribute, item.field.is_protected,
                           item.field.is_numeric, item.is_hidden, item.is_intense, item.is_modified, item.has_pen});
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
      cell.character = field.is_protected && page != nullptr ? page->to_unicode(fields->code_at(position)) : 0;
    }
  }
  return view;
}

}  // namespace openpcomm
