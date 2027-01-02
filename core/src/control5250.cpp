// SPDX-License-Identifier: AGPL-3.0-only
#include "control5250.h"

#include <algorithm>

#include "openpcomm/archive.h"
#include "reader5250.h"

namespace openpcomm {

namespace {

// The minor structures. Those of a selection field and of a scroll bar use
// the same numbers.
constexpr std::uint8_t kAttributeStructure = 0x01, kIndicatorStructure = 0x02, kScrollStructure = 0x03,
                       kSeparatorStructure = 0x09, kChoiceStructure = 0x10;
/// In the third byte of a minor structure: it is for this type of display.
constexpr std::uint8_t kForThisDisplay = 0x80;

// The characters that the host sees.
constexpr std::uint8_t kPeriod = 0x4b, kLess = 0x4c, kAsterisk = 0x5c, kDash = 0x60, kSlash = 0x61, kGreater = 0x6e,
                       kColon = 0x7a, kCapitalA = 0xc1, kSmallV = 0xa5;
constexpr std::uint8_t kBlue = 0x3a, kBlueReverse = 0x3b, kReverse = 0x21, kIntenseReverse = 0x23;

/// The operator error for a choice that the user cannot select.
constexpr int kChoiceNotAvailable = 84;

/// Write an ending attribute if it does not fall on the border of a window.
void put_end_attribute(Screen5250& screen, int position) {
  if (position < screen.size() && !screen.on_window_border(position)) {
    screen.put_code(position, ds5250::kNormal);
  }
}

/// Change a capital letter to a small letter.
char32_t fold(char32_t character) {
  const bool capital = (character >= U'A' && character <= U'Z') ||
                       (character >= 0xc0 && character <= 0xde && character != 0xd7);
  return capital ? character + 0x20 : character;
}

}  // namespace

// ---------------------------------------------------------------------------
// The base class

ControlEvent Control5250::key(Key, int) { return {}; }
ControlEvent Control5250::type_character(char32_t, int, const CodePage&) { return {}; }
ControlEvent Control5250::press(int, int) { return {}; }
ControlEvent Control5250::drag(int, int) { return {}; }

std::shared_ptr<Control5250> Control5250::make(Type type) {
  switch (type) {
    case Type::Selection: return std::make_shared<SelectionField5250>();
    case Type::ScrollBar: return std::make_shared<ScrollBar5250>();
    default: return nullptr;
  }
}

void DefinedControl::define(const Place& place, ByteView field) {
  place_ = place;
  definition_.assign(field.begin(), field.end());
  build(definition_);
}

void DefinedControl::archive(Archive& archive, const ScreenSize& size) {
  // A control of a larger screen would write after the end of this screen.
  archive.range(place_.size.rows, size.rows, size.rows);
  archive.range(place_.size.columns, size.columns, size.columns);
  archive.range(place_.address, 0, place_.size.rows * place_.size.columns - 1);
  archive.value(place_.color);
  archive.list(definition_);
  if (archive.loading()) {
    try {
      build(definition_);
    } catch (const DataStreamError&) {
      archive.fail();
      return;
    }
  }
  archive_state(archive);
}

void define_control(Screen5250& screen, int address, ByteView field, std::shared_ptr<DefinedControl> control) {
  require(address >= 0 && address < screen.size(), ds5250::sense::kBadAddress);
  control->define({address, screen.screen_size(), screen.color()}, field);
  const int start = control->address();
  int index = screen.find_field_start(start);
  if (index >= 0) {
    if (const auto old = screen.fields()[index].control) {
      old->clear(screen);
    }
  } else {
    InputField5250 entry;
    entry.start = start;
    entry.length = 1;
    const auto place = screen.add_field(std::move(entry));
    require(place.has_value(), ds5250::sense::kTableFull);
    index = *place;
  }
  InputField5250& entry = screen.fields()[index];
  entry.format = control->format();
  entry.control = control;
  control->draw(screen);
  control->draw_once(screen);
}

// ---------------------------------------------------------------------------
// The slider

ScrollTrack::ScrollTrack(const Shape& shape)
    : shape_(shape), arrow_attribute_(ds5250::kIntense), shaft_attribute_(ds5250::kIntense) {
  require(shape.shown <= shape.total && shape.first <= shape.total - shape.shown, ds5250::sense::kBadScrollBar);
  if (shape.horizontal) {
    parts_ = {{{kLess, Glyph5250::ArrowLeft},
               {kGreater, Glyph5250::ArrowRight},
               {kDash, Glyph5250::Shaft},
               {kAsterisk, Glyph5250::Slider}}};
  } else {
    parts_ = {{{kCapitalA, Glyph5250::ArrowUp},
               {kSmallV, Glyph5250::ArrowDown},
               {kColon, Glyph5250::Shaft},
               {kAsterisk, Glyph5250::Slider}}};
  }
}

void ScrollTrack::read_look(ByteView minor, bool color) {
  constexpr std::size_t kFirstCharacter = 8;
  if (!(optional_byte(minor, 3) & kForThisDisplay)) {
    return;
  }
  arrow_attribute_ = attribute_or(minor, 4, color, arrow_attribute_);
  shaft_attribute_ = attribute_or(minor, 6, color, shaft_attribute_);
  for (std::size_t i = 0; i < kPartCount; ++i) {
    if (const std::uint8_t code = optional_byte(minor, kFirstCharacter + i); code != 0) {
      parts_[i] = {code, Glyph5250::None};
    }
  }
}

/// Return true if the track is long enough for arrows.
bool ScrollTrack::has_arrows() const {
  constexpr int kShortestWithArrows = 5;
  return shape_.length >= kShortestWithArrows;
}

/// Return the number of a position in the track, or -1.
int ScrollTrack::index_of(int position) const {
  const int distance = position - shape_.start;
  const int index = distance / step();
  return distance >= 0 && distance % step() == 0 && index < shape_.length ? index : -1;
}

/// Return the number of the position in the track that is nearest. The
/// number can be before the start or after the end.
int ScrollTrack::nearest_index(int position) const {
  return shape_.horizontal ? position % shape_.columns - shape_.start % shape_.columns
                           : position / shape_.columns - shape_.start / shape_.columns;
}

int ScrollTrack::slider_length() const {
  if (shape_.total == 0) {
    return shaft_length();
  }
  const auto length = static_cast<std::uint64_t>(shaft_length()) * shape_.shown / shape_.total;
  return std::max(1, static_cast<int>(length));
}

int ScrollTrack::slider_start() const {
  const int space = shaft_length() - slider_length();
  return hidden() == 0 ? 0 : static_cast<int>(static_cast<std::uint64_t>(space) * shape_.first / hidden());
}

void ScrollTrack::draw(Screen5250& screen) const {
  const int slider = slider_start() + has_arrows(), slider_end = slider + slider_length();
  for (int i = 0; i < shape_.length; ++i) {
    const bool arrow = has_arrows() && (i == 0 || i == shape_.length - 1);
    const Part part = arrow ? (i == 0 ? kBack : kForward) : (i >= slider && i < slider_end ? kSlider : kEmpty);
    const int position = shape_.start + i * step();
    screen.put_glyph(position, parts_[part].code, parts_[part].glyph);
    if (!shape_.horizontal) {
      screen.put_code(position - 1, arrow ? arrow_attribute_ : shaft_attribute_);
      put_end_attribute(screen, position + 1);
    }
  }
  if (shape_.horizontal) {
    screen.put_code(shape_.start - 1, arrow_attribute_);
    put_end_attribute(screen, shape_.start + shape_.length);
  }
}

/// Make a scroll request.
/// @param forward   True for the data below or on the right.
/// @param distance  The number of rows or columns. 0 is for a page.
ControlEvent ScrollTrack::request(bool forward, std::uint32_t distance) {
  using namespace ds5250;
  distance_ = distance;
  ControlEvent event;
  event.handled = event.changed = true;
  event.aid = shape_.horizontal ? (forward ? aid::kRollRight : aid::kRollLeft) : (forward ? aid::kRollUp : aid::kRollDown);
  return event;
}

ControlEvent ScrollTrack::press(int position) {
  ControlEvent nothing;
  nothing.handled = true;
  const int index = index_of(position) - has_arrows();
  if (has_arrows() && index < 0) {
    return shape_.first == 0 ? nothing : request(false, 1);
  }
  if (has_arrows() && index == shaft_length()) {
    return shape_.first == hidden() ? nothing : request(true, 1);
  }
  const int slider = slider_start();
  if (index < slider) {
    return request(false, 0);
  }
  return index < slider + slider_length() ? nothing : request(true, 0);
}

ControlEvent ScrollTrack::drag(int from, int to) {
  ControlEvent event;
  event.handled = true;
  const int slider = slider_start(), space = shaft_length() - slider_length();
  const int index = index_of(from) - has_arrows();
  if (index < slider || index >= slider + slider_length() || space == 0) {
    return event;
  }
  const int place = std::clamp(slider + nearest_index(to) - nearest_index(from), 0, space);
  if (place == slider) {
    return event;
  }
  const auto first = static_cast<std::uint32_t>(static_cast<std::uint64_t>(hidden()) * place / space);
  if (first == shape_.first) {
    return event;
  }
  return first > shape_.first ? request(true, first - shape_.first) : request(false, shape_.first - first);
}

Bytes ScrollTrack::distance() const {
  Bytes out;
  append16(out, static_cast<int>(distance_ >> 16));
  append16(out, static_cast<int>(distance_ & 0xffff));
  return out;
}

// ---------------------------------------------------------------------------
// The selection field: its properties

namespace {

// The first flag byte.
constexpr std::uint8_t kMouseMask = 0xc0, kWithoutMouse = 0x40, kAutoEnter = 0x04, kAutoSelect = 0x02,
                       kFieldModified = 0x01;
// The second flag byte.
constexpr std::uint8_t kHasScrollBar = 0x80, kReplaceUnavailable = 0x20, kInputOnlyCursor = 0x10,
                       kTabMovesInField = 0x08, kArrowsStay = 0x04;
// The third flag byte.
constexpr std::uint8_t kDeselectOnUnlock = 0x80;

// The types.
constexpr std::uint8_t kMenuBar = 0x01, kButtons = 0x41, kButtonsInMenu = 0x51;

// The types of indicators for a display with pictures.
constexpr std::uint8_t kIndicatorLeft = 0x0, kButtonBox = 0x2, kTightButtonBox = 0x4,
                       kTightButtonCharacters = 0x5, kPlainButtonBox = 0x6, kNoIndicator = 0xf;
constexpr std::uint8_t kUnderlineMnemonic = 1, kNoMnemonic = 7;

// The flags of a choice: first the keys that ask for more choices.
constexpr std::uint8_t kScrollUp = 0x40, kScrollDown = 0x20, kScrollLeft = 0x10, kScrollRight = 0x08;

}  // namespace

std::uint16_t SelectionField5250::format() const { return flags_[0] & kFieldModified ? ffw::kModified : 0; }
bool SelectionField5250::is_for_mouse(ByteView field) {
  return (optional_byte(field, 5) & kMouseMask) != kWithoutMouse;
}
bool SelectionField5250::input_only_cursor() const { return flags_[1] & kInputOnlyCursor; }
bool SelectionField5250::has_indicators() const { return indicator_type_ == kIndicatorLeft; }
bool SelectionField5250::is_menu_bar() const { return type_ == kMenuBar; }
bool SelectionField5250::is_button() const { return type_ == kButtons || type_ == kButtonsInMenu; }
bool SelectionField5250::is_multiple() const { return (type_ & 0x0f) == 2; }
bool SelectionField5250::is_pull_down() const { return type_ >> 4 == 3 || type_ == kButtonsInMenu; }
bool SelectionField5250::in_one_row() const { return is_menu_bar() || rows_ == 1; }
bool SelectionField5250::auto_enter() const { return flags_[0] & kAutoEnter; }
std::uint8_t SelectionField5250::cancel_aid() const { return is_pull_down() ? cancel_aid_ : 0; }

/// Return the position after the last character of a choice.
int SelectionField5250::end_of(const Choice& choice) const {
  return choice.start + (choice.text.empty() ? text_size_ : static_cast<int>(choice.text.size()));
}

/// Return the number of columns from one attribute to the attribute of the
/// next choice, without the text.
int SelectionField5250::pitch() const {
  if (indicator_type_ == kTightButtonBox || indicator_type_ == kTightButtonCharacters) {
    return 1;  // The two attributes use the same position.
  }
  return lead() + 1 + padding_;
}

void SelectionField5250::build(ByteView field) {
  constexpr std::size_t kMajorLength = 20, kScrollLength = 8;
  namespace sense = ds5250::sense;
  require(field.size() > kMajorLength, sense::kBadFieldLength);
  std::copy_n(field.begin() + 4, 3, flags_);
  type_ = field[7];
  indicator_type_ = field[8] >> 4;
  technique_ = field[8] & 7;
  text_size_ = field[13];
  rows_ = is_menu_bar() ? 1 : field[14];
  columns_ = field[15];
  padding_ = columns_ == 1 ? 0 : field[16];
  select_character_ = field[18];
  cancel_aid_ = field[19];
  require(is_menu_bar() || is_button() || (type_ >= 0x11 && type_ <= 0x32 && (type_ & 0x0f) >= 1 && (type_ & 0x0f) <= 2),
          sense::kBadFieldParameter);
  // A button needs its own types of indicators, and only it can have them.
  const bool button_look = indicator_type_ >= kButtonBox && indicator_type_ <= kPlainButtonBox;
  require(is_button() ? button_look || indicator_type_ == kNoIndicator
                      : indicator_type_ == kNoIndicator || (has_indicators() && !is_menu_bar()),
          sense::kBadFieldParameter);
  require(text_size_ > 0 && rows_ > 0 && columns_ > 0, sense::kBadFieldParameter);

  const bool color = place().color;
  const std::uint8_t unavailable = color ? kBlue : ds5250::kNormal;
  attributes_ = {kReverse,
                 has_indicators() ? kReverse : kIntenseReverse,
                 color ? kBlueReverse : kReverse,
                 ds5250::kNormal,
                 has_indicators() ? ds5250::kNormal : ds5250::kIntense,
                 unavailable,
                 ds5250::kNormal,
                 ds5250::kNormal};
  if (is_button()) {
    off_ = {kLess, Glyph5250::None};
    on_ = {kGreater, Glyph5250::None};
  } else if (is_multiple()) {
    off_ = {ds5250::kBlank, Glyph5250::CheckOff};
    on_ = {select_character_ != 0 ? select_character_ : kSlash, Glyph5250::CheckOn};
  } else {
    off_ = {kPeriod, Glyph5250::RadioOff};
    on_ = {kSlash, Glyph5250::RadioOn};
  }
  unavailable_character_ = kAsterisk;
  choices_.clear();
  separator_.clear();

  Reader5250 in(field.subspan(kMajorLength));
  has_track_ = flags_[1] & kHasScrollBar;
  ScrollTrack::Shape shape;
  if (has_track_) {
    constexpr int kFewestRows = 3;
    const ByteView numbers = in.take(kScrollLength, sense::kBadFieldLength);
    require(!is_menu_bar() && !is_button() && rows_ >= kFewestRows, sense::kBadScrollBar);
    shape = {false, 0, rows_, place().size.columns, read_number32(numbers, 1), read_number32(numbers, 5),
             static_cast<std::uint32_t>(rows_)};
  }
  ByteView look;
  while (!in.at_end()) {
    const ByteView minor = in.minor_structure();
    switch (minor[1]) {
      case kChoiceStructure: read_choice(minor); break;
      case kAttributeStructure: read_attributes(minor); break;
      case kIndicatorStructure: read_indicators(minor); break;
      case kScrollStructure: look = minor; break;
      case kSeparatorStructure: separator_.assign(minor.begin(), minor.end()); break;
      default: break;
    }
  }
  lay_out();
  if (has_track_) {
    const int last = column() + columns_ * text_size_ + (columns_ - 1) * pitch();
    shape.start = row() * place().size.columns + last + 2;
    require(last + 3 < place().size.columns && row() + rows_ <= place().size.rows, sense::kScrollBarPastEnd);
    track_ = ScrollTrack(shape);
    track_.read_look(look, color);
  }
  check();
}

void SelectionField5250::read_attributes(ByteView minor) {
  if (!(optional_byte(minor, 3) & kForThisDisplay)) {
    return;
  }
  for (std::size_t i = 0; i < kAttributeCount; ++i) {
    attributes_[i] = attribute_or(minor, 4 + 2 * i, place().color, attributes_[i]);
  }
}

void SelectionField5250::read_indicators(ByteView minor) {
  if (optional_byte(minor, 3) & kForThisDisplay) {
    Indicator* const targets[] = {&off_, &on_};
    for (std::size_t i = 0; i < std::size(targets); ++i) {
      if (const std::uint8_t code = optional_byte(minor, 4 + i); code != 0) {
        *targets[i] = {code, Glyph5250::None};
      }
    }
  }
  if (const std::uint8_t code = optional_byte(minor, 6); code != 0) {
    unavailable_character_ = code;
  }
}

/// Read one choice. The choices that are for other displays are not used.
void SelectionField5250::read_choice(ByteView minor) {
  constexpr std::uint8_t kSelectedState = 0x40, kUnavailableState = 0x80, kNewRow = 0x20, kHasMnemonic = 0x08,
                         kHasAid = 0x04, kDigitMask = 0x03, kNoCursor = 0x80;
  require(minor.size() >= 5, ds5250::sense::kBadMinorLength);
  if (!(minor[4] & kForThisDisplay)) {
    return;
  }
  Choice choice;
  choice.unavailable = minor[2] & kUnavailableState;
  choice.selected = minor[2] & kSelectedState && !choice.unavailable;
  choice.new_row = minor[2] & kNewRow && is_menu_bar();
  choice.no_cursor = minor[3] & kNoCursor;
  choice.scroll = minor[3] & (kScrollUp | kScrollDown | kScrollLeft | kScrollRight);
  Reader5250 in(minor.subspan(5));
  if (minor[2] & kHasMnemonic) {
    choice.mnemonic = in.byte();
  }
  if (minor[2] & kHasAid) {
    choice.aid = in.byte();
  }
  in.take(minor[2] & kDigitMask, ds5250::sense::kBadMinorLength);
  const ByteView text = in.rest();
  if (text.empty() && in_one_row()) {
    return;
  }
  const bool marks = is_button() && indicator_type_ != kPlainButtonBox && indicator_type_ != kNoIndicator;
  const auto space = static_cast<std::size_t>(std::max(text_size_ - 2 * marks, 0));
  choice.text.assign(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(text.size(), space)));
  if (technique_ == kNoMnemonic || choice.mnemonic >= static_cast<int>(choice.text.size())) {
    choice.mnemonic = -1;
  }
  if (!choice.text.empty()) {
    if (choice.unavailable && flags_[1] & kReplaceUnavailable && !place().color) {
      choice.text.front() = unavailable_character_;
    }
    if (marks) {
      const bool box = indicator_type_ == kButtonBox || indicator_type_ == kTightButtonBox;
      choice.text.insert(choice.text.begin(), box ? ds5250::kBlank : off_.code);
      choice.text.push_back(box ? ds5250::kBlank : on_.code);
      choice.mnemonic += choice.mnemonic >= 0;
      choice.button_end = static_cast<int>(choice.text.size()) - 1;
    }
    if (!in_one_row()) {
      choice.text.resize(static_cast<std::size_t>(text_size_), ds5250::kBlank);
    }
  }
  choices_.push_back(std::move(choice));
}

/// Find the position of each choice.
void SelectionField5250::lay_out() {
  int attribute = column(), line = 0;
  for (std::size_t i = 0; i < choices_.size(); ++i) {
    Choice& choice = choices_[i];
    if (in_one_row()) {
      if (choice.new_row && i > 0) {
        ++line;
        attribute = column();
      }
    } else {
      line = static_cast<int>(i) / columns_;
      attribute = column() + static_cast<int>(i) % columns_ * (text_size_ + pitch());
    }
    choice.row = row() + line;
    choice.start = choice.row * place().size.columns + attribute + 1;
    const int end = attribute + 1 + end_of(choice) - choice.start;
    require(attribute + 1 - lead() >= 0 && end < place().size.columns && choice.row < place().size.rows,
            ds5250::sense::kChoicePastEnd);
    attribute += end_of(choice) - choice.start + pitch();
  }
}

/// Stop if the choices do not agree with the rules.
void SelectionField5250::check() const {
  const auto most = static_cast<std::size_t>(rows_ * columns_);
  require(choices_.size() <= most, ds5250::sense::kTooManyChoices);
  require(std::ranges::any_of(choices_, &Choice::accepts_cursor), ds5250::sense::kNoCursorChoice);
  require(is_multiple() || std::ranges::count_if(choices_, &Choice::selected) <= 1, ds5250::sense::kTwoDefaults);
}

// ---------------------------------------------------------------------------
// The selection field on the screen

/// Return the index of the choice that uses a position, or -1.
int SelectionField5250::choice_at(int position) const {
  const auto found = std::ranges::find_if(choices_, [&](const Choice& choice) {
    return !choice.text.empty() && position >= choice.start - lead() && position < end_of(choice);
  });
  return found == choices_.end() ? -1 : static_cast<int>(found - choices_.begin());
}

bool SelectionField5250::contains(int position) const {
  return choice_at(position) >= 0 || (has_track_ && track_.contains(position));
}

std::optional<int> SelectionField5250::cursor_position(bool last) const {
  if (last && flags_[1] & kTabMovesInField) {
    const auto found = std::find_if(choices_.rbegin(), choices_.rend(), [](const Choice& c) { return c.accepts_cursor(); });
    return found->start;
  }
  return std::ranges::find_if(choices_, &Choice::accepts_cursor)->start;
}

int SelectionField5250::snap(int position) const {
  const int index = choice_at(position);
  for (int distance = 0; index >= 0 && distance < static_cast<int>(choices_.size()); ++distance) {
    for (const int i : {index + distance, index - distance}) {
      if (i >= 0 && i < static_cast<int>(choices_.size()) && choices_[i].accepts_cursor()) {
        return choices_[i].start;
      }
    }
  }
  return position;
}

std::uint8_t SelectionField5250::attribute_of(const Choice& choice, bool has_cursor) const {
  if (choice.unavailable) {
    return attributes_[has_cursor ? kCursorUnavailable : kUnavailable];
  }
  if (choice.selected) {
    return attributes_[has_cursor ? kCursorSelected : kSelected];
  }
  return attributes_[has_cursor ? kCursorAvailable : kAvailable];
}

void SelectionField5250::draw_choice(Screen5250& screen, const Choice& choice) const {
  const bool empty = choice.text.empty();
  if (has_indicators()) {
    screen.put_code(choice.start - 3, attributes_[choice.unavailable ? kUnavailableIndicator : kIndicator]);
    const Indicator mark = empty ? Indicator{} : choice.selected ? on_ : off_;
    screen.put_glyph(choice.start - 2, mark.code, mark.glyph);
  }
  const bool has_cursor = choice.accepts_cursor() && screen.cursor() >= choice.start && screen.cursor() < end_of(choice);
  screen.put_code(choice.start - 1, empty ? ds5250::kNormal : attribute_of(choice, has_cursor));
  for (int i = 0; i < end_of(choice) - choice.start; ++i) {
    screen.put_code(choice.start + i, empty ? std::uint8_t{0} : choice.text[i]);
  }
  put_end_attribute(screen, end_of(choice));
  if (empty) {
    return;
  }
  if (indicator_type_ == kButtonBox || indicator_type_ == kTightButtonBox) {
    screen.put_glyph(choice.start, choice.text.front(), Glyph5250::ButtonLeft);
    screen.put_glyph(choice.start + choice.button_end, choice.text[choice.button_end], Glyph5250::ButtonRight);
  }
  if (choice.mnemonic >= 0 && technique_ == kUnderlineMnemonic) {
    screen.cell(choice.start + choice.mnemonic).underline = true;
  }
}

void SelectionField5250::draw(Screen5250& screen) const {
  // The attribute of a button can be on the last attribute of the button
  // before it. Thus the order is important.
  for (const Choice& choice : choices_) {
    draw_choice(screen, choice);
  }
  if (has_track_) {
    track_.draw(screen);
  }
}

void SelectionField5250::draw_once(Screen5250& screen) const {
  constexpr std::uint8_t kUseCharacter = 0x80, kNoAttributes = 0x40;
  if (separator_.empty() || choices_.back().row + 1 >= screen.rows()) {
    return;
  }
  const int line = (choices_.back().row + 1) * screen.columns() - 1;
  const std::uint8_t flags = optional_byte(separator_, 3), code = optional_byte(separator_, 8);
  int first = optional_byte(separator_, 4), last = optional_byte(separator_, 5);
  require(first > 0 && first < last && last <= screen.columns(), ds5250::sense::kBadMinorParameter);
  if (!(flags & kNoAttributes)) {
    screen.put_code(line + first++, attribute_or(separator_, 6, screen.color(), screen.color() ? kBlue : ds5250::kNormal));
    screen.put_code(line + last--, ds5250::kNormal);
  }
  const bool custom = flags & kUseCharacter && code != 0;
  for (int column = first; column <= last; ++column) {
    screen.put_glyph(line + column, custom ? code : kDash, custom ? Glyph5250::None : Glyph5250::Horizontal);
  }
}

void SelectionField5250::clear(Screen5250& screen) const {
  for (const Choice& choice : choices_) {
    for (int position = choice.start - lead(); position <= end_of(choice); ++position) {
      screen.put_code(position, 0);
    }
  }
}

Bytes SelectionField5250::data() const {
  constexpr std::uint8_t kChosen = 0xf1;
  constexpr int kFirstNumber = 0x20;
  Bytes out;
  if (is_multiple()) {
    out.resize(static_cast<std::size_t>(rows_ * columns_), 0);
    for (std::size_t i = 0; i < choices_.size(); ++i) {
      out[i] = choices_[i].selected ? kChosen : 0;
    }
  } else {
    const auto found = std::ranges::find_if(choices_, &Choice::selected);
    append16(out, found == choices_.end() ? 0 : static_cast<int>(found - choices_.begin()) + kFirstNumber);
  }
  if (has_track_) {
    append(out, track_.distance());
  }
  return out;
}

// ---------------------------------------------------------------------------
// The selection field and the user

ControlEvent SelectionField5250::move_to(int index) const {
  ControlEvent event;
  event.handled = true;
  event.cursor = choices_[index].start;
  return event;
}

/// Select a choice.
/// @param index   The choice.
/// @param toggle  True to deselect a choice that is selected.
ControlEvent SelectionField5250::select(int index, bool toggle) {
  if (!choices_[index].accepts_cursor() || choices_[index].unavailable) {
    ControlEvent event;
    event.handled = true;
    event.error = kChoiceNotAvailable;
    return event;
  }
  if (toggle && choices_[index].selected) {
    return deselect(index);
  }
  for (Choice& choice : choices_) {
    choice.selected = choice.selected && is_multiple();
  }
  choices_[index].selected = true;
  ControlEvent event = move_to(index);
  event.changed = true;
  event.aid = auto_enter() ? ds5250::aid::kEnter : 0;
  return event;
}

ControlEvent SelectionField5250::deselect(int index) {
  ControlEvent event = move_to(index);
  event.changed = std::exchange(choices_[index].selected, false);
  return event;
}

/// Move to the next choice in the order of the choices.
/// @param index      The choice with the cursor.
/// @param direction  1 or -1.
/// @return An event that is not handled if there is no other choice.
ControlEvent SelectionField5250::step(int index, int direction) const {
  for (index += direction; index >= 0 && index < static_cast<int>(choices_.size()); index += direction) {
    if (choices_[index].accepts_cursor()) {
      return move_to(index);
    }
  }
  return {};
}

/// Do a cursor key.
ControlEvent SelectionField5250::arrow(Key key, int index) const {
  using namespace ds5250;
  struct Arrow {
    Key key;
    std::uint8_t flag, aid;
    bool vertical;
    int direction;
  };
  static constexpr Arrow kArrows[] = {{Key::Up, kScrollUp, aid::kRollDown, true, -1},
                                      {Key::Down, kScrollDown, aid::kRollUp, true, 1},
                                      {Key::Left, kScrollLeft, aid::kRollLeft, false, -1},
                                      {Key::Right, kScrollRight, aid::kRollRight, false, 1}};
  const Arrow& arrow = *std::ranges::find(kArrows, key, &Arrow::key);
  const Choice& from = choices_[index];
  ControlEvent event;
  event.handled = true;
  if (from.scroll & arrow.flag) {
    event.aid = arrow.aid;
    return event;
  }
  // Find the nearest choice in the same row or in the same column.
  const int count = static_cast<int>(choices_.size());
  const int from_column = from.start % place().size.columns;
  int best = -1, opposite = -1;
  for (int i = index + arrow.direction; i >= 0 && i < count; i += arrow.direction) {
    const Choice& choice = choices_[i];
    const int first = choice.start % place().size.columns;
    const bool in_line = arrow.vertical ? choice.row != from.row && from_column >= first - lead() &&
                                              from_column < first + end_of(choice) - choice.start
                                        : choice.row == from.row;
    if (in_line && choice.accepts_cursor()) {
      best = i;
      break;
    }
  }
  if (best >= 0) {
    return move_to(best);
  }
  if (!(flags_[1] & kArrowsStay)) {
    // Leave the field. The terminal moves the cursor from the last position.
    event.handled = false;
    if (!arrow.vertical) {
      event.cursor = arrow.direction < 0 ? from.start - lead() : end_of(from);
    }
    return event;
  }
  // The cursor goes to the other end of the line.
  for (int i = index - arrow.direction; i >= 0 && i < count; i -= arrow.direction) {
    const Choice& choice = choices_[i];
    const bool in_line = arrow.vertical ? choice.start % place().size.columns == from_column : choice.row == from.row;
    if (in_line && choice.accepts_cursor()) {
      opposite = i;
    }
  }
  return opposite >= 0 ? move_to(opposite) : event;
}

ControlEvent SelectionField5250::key(Key key, int cursor) {
  const int index = choice_at(cursor);
  if (index < 0) {
    return {};
  }
  switch (key) {
    case Key::Up:
    case Key::Down:
    case Key::Left:
    case Key::Right: return arrow(key, index);
    case Key::Tab: return flags_[1] & kTabMovesInField ? step(index, 1) : ControlEvent{};
    case Key::BackTab: return flags_[1] & kTabMovesInField ? step(index, -1) : ControlEvent{};
    case Key::Delete: return deselect(index);
    case Key::Enter: {
      if (!(flags_[0] & kAutoSelect)) {
        return {};
      }
      ControlEvent event = select(index, false);
      if (event.error == 0) {
        const std::uint8_t own = choices_[index].aid;
        event.aid = own != 0 && !auto_enter() ? own : ds5250::aid::kEnter;
      }
      return event;
    }
    default: return {};
  }
}

ControlEvent SelectionField5250::type_character(char32_t character, int cursor, const CodePage& codepage) {
  const int index = choice_at(cursor);
  if (index < 0) {
    return {};
  }
  if (character == U' ') {
    return select(index, true);
  }
  if (character == U'/' || (select_character_ != 0 && fold(codepage.to_unicode(select_character_)) == fold(character))) {
    return select(index, false);
  }
  for (std::size_t i = 0; i < choices_.size(); ++i) {
    const Choice& choice = choices_[i];
    if (choice.mnemonic >= 0 && fold(codepage.to_unicode(choice.text[choice.mnemonic])) == fold(character)) {
      return select(static_cast<int>(i), false);
    }
  }
  ControlEvent event;
  event.handled = true;
  event.error = kChoiceNotAvailable;
  return event;
}

ControlEvent SelectionField5250::press(int position, int) {
  if (const int index = choice_at(position); index >= 0) {
    return select(index, true);
  }
  return has_track_ && track_.contains(position) ? track_.press(position) : ControlEvent{};
}

ControlEvent SelectionField5250::drag(int from, int to) {
  return has_track_ && track_.contains(from) ? track_.drag(from, to) : ControlEvent{};
}

void SelectionField5250::erase() {
  for (Choice& choice : choices_) {
    choice.selected = false;
  }
}

bool SelectionField5250::on_unlock() {
  if (!(flags_[2] & kDeselectOnUnlock) || std::ranges::none_of(choices_, &Choice::selected)) {
    return false;
  }
  erase();
  return true;
}

void SelectionField5250::archive_state(Archive& archive) {
  for (Choice& choice : choices_) {
    archive.value(choice.selected);
  }
}

// ---------------------------------------------------------------------------
// The scroll bar

namespace {
constexpr std::uint8_t kHorizontal = 0x80, kMoveCursor = 0x40;
}  // namespace

bool ScrollBar5250::horizontal() const { return flags_ & kHorizontal; }

std::uint16_t ScrollBar5250::format() const { return flags_ & kFieldModified ? ffw::kModified : 0; }

void ScrollBar5250::build(ByteView field) {
  constexpr std::size_t kMajorLength = 15;
  constexpr int kShortest = 3, kShortestHorizontal = 7;
  namespace sense = ds5250::sense;
  require(field.size() >= kMajorLength, sense::kBadFieldLength);
  flags_ = field[4];
  size_ = field[14];
  const int columns = place().size.columns;
  require(size_ >= (horizontal() ? kShortestHorizontal : kShortest), sense::kBadScrollBar);
  require(horizontal() ? column() + size_ <= columns : column() + 2 < columns && row() + size_ <= place().size.rows,
          sense::kScrollBarPastEnd);
  ScrollTrack::Shape shape{horizontal(), row() * columns + column() + 1, horizontal() ? size_ - 2 : size_, columns,
                           read_number32(field, 7), read_number32(field, 11), static_cast<std::uint32_t>(size_)};
  track_ = ScrollTrack(shape);
  for (Reader5250 in(field.subspan(kMajorLength)); !in.at_end();) {
    if (const ByteView minor = in.minor_structure(); minor[1] == kScrollStructure) {
      track_.read_look(minor, place().color);
    }
  }
}

void ScrollBar5250::draw(Screen5250& screen) const { track_.draw(screen); }

void ScrollBar5250::clear(Screen5250& screen) const {
  for (int i = 0; i < size_; ++i) {
    for (int j = 0; j < (horizontal() ? 1 : 3); ++j) {
      screen.put_code(address() + (horizontal() ? i : i * screen.columns() + j), 0);
    }
  }
}

/// Add the new position of the cursor if the host wants it.
ControlEvent ScrollBar5250::with_cursor(ControlEvent event, int position) const {
  if (event.aid != 0 && flags_ & kMoveCursor) {
    event.cursor = position;
  }
  return event;
}

ControlEvent ScrollBar5250::press(int position, int) {
  return track_.contains(position) ? with_cursor(track_.press(position), position) : ControlEvent{};
}

ControlEvent ScrollBar5250::drag(int from, int to) {
  return track_.contains(from) ? with_cursor(track_.drag(from, to), from) : ControlEvent{};
}

}  // namespace openpcomm
