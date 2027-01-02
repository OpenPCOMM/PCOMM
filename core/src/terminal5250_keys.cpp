// SPDX-License-Identifier: AGPL-3.0-only
// The keyboard and the mouse of a 5250 terminal, and the rules for input
// fields. The manual is the IBM 5494 Remote Control Unit Functions
// Reference (SC30-3533), chapters 13 and 14.
#include <algorithm>

#include "ds5250.h"
#include "openpcomm/terminal5250.h"
#include "operator_error5250.h"

namespace openpcomm {

using namespace ds5250;
using namespace operator_error;

namespace {

/// Change a small letter to a capital letter.
char32_t to_capital(char32_t character) {
  constexpr char32_t kDivide = 0xf7;
  const bool small = (character >= U'a' && character <= U'z') ||
                     (character >= 0xe0 && character <= 0xfe && character != kDivide);
  return small ? character - 0x20 : character;
}

bool is_digit(char32_t character) { return character >= U'0' && character <= U'9'; }
bool is_digit_code(std::uint8_t code) { return code >= kZero && code <= kZero + 9; }

/// Return true for a letter of a Latin alphabet.
bool is_letter(char32_t character) {
  const char32_t capital = to_capital(character);
  return (capital >= U'A' && capital <= U'Z') || (capital >= 0xc0 && capital != 0xd7 && capital != 0xf7);
}

/// Check a character against the type of a field.
/// @return The operator error, or 0.
int check_character(const InputField5250& field, char32_t character) {
  switch (field.shift()) {
    case Shift5250::AlphaOnly:
      return is_letter(character) || std::u32string_view(U",.- ").find(character) != std::u32string_view::npos
                 ? 0
                 : kLettersOnly;
    case Shift5250::NumericOnly:
      return is_digit(character) || std::u32string_view(U"+-,. ").find(character) != std::u32string_view::npos
                 ? 0
                 : kNumericOnly;
    case Shift5250::DigitsOnly: return is_digit(character) ? 0 : kDigitsOnly;
    case Shift5250::SignedNumeric: return is_digit(character) ? 0 : kSignedDigitsOnly;
    case Shift5250::InputOutput: return kDeviceField;
    default: return 0;
  }
}

/// Return the code of a key that sends the same data on all screens, or 0.
std::uint8_t aid_of(Key key) {
  switch (key) {
    case Key::Enter: return aid::kEnter;
    case Key::Clear: return aid::kClear;
    case Key::Pa1: return aid::kPa1;
    case Key::Pa2: return aid::kPa2;
    case Key::Pa3: return aid::kPa3;
    case Key::Help: return aid::kHelp;
    case Key::Print: return aid::kPrint;
    case Key::RollUp: return aid::kRollUp;
    case Key::RollDown: return aid::kRollDown;
    default: break;
  }
  const int number = static_cast<int>(key) - static_cast<int>(Key::Pf1);
  if (number >= 0 && number < 24) {
    return static_cast<std::uint8_t>(number < 12 ? aid::kPf1 + number : aid::kPf13 + number - 12);
  }
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Errors

/// Return the row for errors, from 0.
int Terminal5250::error_row() const {
  const int row = screen_.header().error_row;
  return row >= 1 && row <= screen_.rows() ? row - 1 : screen_.rows() - 1;
}

/// Show an operator error. The user must press Reset.
void Terminal5250::show_error(int code) {
  constexpr std::size_t kDigits = 4;
  state_ = State::Error;
  error_code_ = code;
  const std::string number = std::to_string(code);
  const std::string message =
      std::string(kDigits - number.size(), '0') + number + "  " + std::string(operator_error::text(code));
  const Bytes codes = options_.codepage->encode(message);
  std::vector<Cell5250> line(static_cast<std::size_t>(screen_.columns()));
  line[0].code = kIntense;
  for (std::size_t i = 0; i < codes.size() && i + 1 < line.size(); ++i) {
    line[i + 1].code = codes[i];
  }
  screen_.show_line(error_row() * screen_.columns(), std::move(line));
}

/// Move the cursor to the start of a field and show an error.
void Terminal5250::error_at_field(int index, int code) {
  screen_.set_cursor(screen_.fields()[screen_.first_segment(index)].start);
  show_error(code);
}

/// Do the Reset key.
void Terminal5250::reset_key() {
  if (state_ == State::SystemRequest) {
    close_system_request();
  } else if (state_ == State::Error) {
    state_ = State::Normal;
    error_code_ = 0;
    screen_.hide_line();
    if (late_unlock_) {
      unlock(*std::exchange(late_unlock_, std::nullopt));
    }
  } else if (state_ == State::Normal) {
    screen_.set_insert_mode(false);
  }
}

// ---------------------------------------------------------------------------
// The system request line

void Terminal5250::open_system_request() {
  system_request_ = {{}, 0, screen_.cursor(), state_, screen_.line(), screen_.line_start()};
  state_ = State::SystemRequest;
  show_system_request();
}

void Terminal5250::close_system_request() {
  state_ = system_request_.state;
  screen_.show_line(system_request_.line_start, system_request_.line);
  screen_.set_cursor(system_request_.cursor);
}

void Terminal5250::show_system_request() {
  std::vector<Cell5250> line(static_cast<std::size_t>(screen_.columns()) - 1);
  line.front().code = kUnderlineSeparator;
  line.push_back({.code = kHidden});
  for (std::size_t i = 0; i < system_request_.text.size(); ++i) {
    line[i + 1].code = system_request_.text[i];
  }
  const int start = (screen_.rows() - 1) * screen_.columns();
  screen_.show_line(start, std::move(line));
  screen_.set_cursor(start + 1 + system_request_.at);
}

/// Do a key in the system request line.
void Terminal5250::system_request_key(Key key) {
  Bytes& text = system_request_.text;
  int& at = system_request_.at;
  const int end = static_cast<int>(text.size());
  switch (key) {
    case Key::Left: at = std::max(at - 1, 0); break;
    case Key::Right: at = std::min(at + 1, end); break;
    case Key::Home: at = 0; break;
    case Key::Backspace:
    case Key::Delete:
      if (key == Key::Backspace && at-- == 0) {
        at = 0;
      } else if (at < end) {
        text.erase(text.begin() + at);
      }
      break;
    case Key::EraseInput:
    case Key::EraseEndOfField: text.resize(key == Key::EraseInput ? at = 0 : at); break;
    case Key::Enter: {
      Bytes data = text;
      while (!data.empty() && data.back() == kBlank) {
        data.pop_back();
      }
      close_system_request();
      send(std::move(data), Opcode5250::None, record_flag::kSystemRequest);
      return;
    }
    default: return;
  }
  show_system_request();
}

// ---------------------------------------------------------------------------
// Keys that send data

/// Return the code of a function key if the host wants its data.
bool Terminal5250::sends_data(std::uint8_t aid) const {
  const auto& masks = screen_.header().command_keys;
  const auto wanted = [&masks](int key) { return !(masks[2 - key / 8] & 1 << key % 8); };
  constexpr int kHalf = 12;
  if (aid >= aid::kPf1 && aid < aid::kPf1 + kHalf) {
    return wanted(aid - aid::kPf1);
  }
  if (aid >= aid::kPf13 && aid < aid::kPf13 + kHalf) {
    return wanted(aid - aid::kPf13 + kHalf);
  }
  switch (aid) {
    case aid::kEnter:
    case aid::kRollUp:
    case aid::kRollDown:
    case aid::kRollLeft:
    case aid::kRollRight:
    case aid::kForwardEdge:
    case aid::kPenAutoEnter: return true;
    default: return aid >= aid::kFirstApplication && aid <= aid::kLastApplication;
  }
}

/// Send a key to the host.
/// @param aid          The code of the key.
/// @param keep_scroll  True if a scroll bar made the request.
void Terminal5250::request(std::uint8_t aid, bool keep_scroll) {
  const bool with_data = sends_data(aid);
  if (!(with_data ? can_send() : can_leave_to_send())) {
    return;
  }
  for (const InputField5250& field : screen_.fields()) {
    if (field.control && !keep_scroll) {
      field.control->forget_scroll();
    }
  }
  request(Request{aid, with_data});
}

void Terminal5250::request(const Request& request) {
  screen_.straighten();
  screen_.set_insert_mode(false);
  forget_position();
  lock();
  request_ = request;
  serve();
}

/// Check the rules for the field of the cursor before a key goes to the
/// host. The function shows the error.
bool Terminal5250::can_leave_to_send() {
  const auto& fields = screen_.fields();
  const int index = screen_.find_field(screen_.cursor());
  if (index >= 0 && !fields[index].control && active_field_ >= 0) {
    if (fields[screen_.first_segment(index)].right_adjust() && !exit_required_) {
      show_error(kFieldExitFirst);
      return false;
    }
    return can_leave(index);
  }
  return true;
}

/// Check all rules that the fields must obey before the data goes to the
/// host. The function shows the error.
bool Terminal5250::can_send() {
  if (!can_leave_to_send()) {
    return false;
  }
  if (screen_.any_modified()) {
    const auto& fields = screen_.fields();
    const auto empty = std::ranges::find_if(fields, [](const InputField5250& field) {
      return field.has(ffw::kMandatoryEnter) && !field.bypass() && !field.modified();
    });
    if (empty != fields.end()) {
      error_at_field(static_cast<int>(empty - fields.begin()), kMandatoryEnter);
      return false;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// The rules for fields

/// Forget what the user did in the field of the cursor.
void Terminal5250::forget_position() {
  active_field_ = -1;
  exit_required_ = false;
}

/// Return the first part of the text field that has the cursor, or show an
/// error and return -1.
int Terminal5250::editable_field() {
  const int index = screen_.find_field(screen_.cursor());
  if (index < 0 || screen_.fields()[screen_.first_segment(index)].bypass() || screen_.fields()[index].control) {
    show_error(kProtected);
    return -1;
  }
  return screen_.first_segment(index);
}

/// Return true if the check digit of a field is correct.
bool Terminal5250::has_correct_check_digit(int index) const {
  constexpr std::uint8_t kModulus10 = 0xa0;
  const InputField5250& field = screen_.fields()[index];
  const auto type = field.control_word(fcw::kSelfCheck);
  Bytes text = screen_.field_text(index);
  if (!type || std::ranges::all_of(text, [](std::uint8_t code) { return code == 0; }) ||
      std::ranges::find(text, kDuplicate) != text.end()) {
    return true;
  }
  if (field.is_signed()) {
    text.pop_back();
  }
  const auto digit = [](std::uint8_t code) { return (code & 0x0f) <= 9 ? code & 0x0f : 0; };
  const int check = digit(text.back());
  int sum = 0, place = 0;
  for (auto code = text.rbegin() + 1; code != text.rend(); ++code, ++place) {
    if (*type == kModulus10) {
      // The digits at the even places count two times. A result of two
      // digits is the sum of its digits.
      const int value = place % 2 == 0 ? digit(*code) * 2 : digit(*code);
      sum += value / 10 + value % 10;
    } else {
      constexpr int kWeights = 6;
      sum += digit(*code) * (place % kWeights + 2);
    }
  }
  const int modulus = *type == kModulus10 ? 10 : 11;
  const int expected = (modulus - sum % modulus) % modulus;
  return check == expected;
}

/// Return true if the user can leave a field, or show an error.
bool Terminal5250::can_leave(int index) {
  if (active_field_ < 0) {
    return true;
  }
  index = screen_.first_segment(index);
  if (screen_.fields()[index].adjust() == Adjust5250::MandatoryFill) {
    const Bytes text = screen_.field_text(index);
    const auto empty = std::ranges::count(text, std::uint8_t{0});
    if (empty != 0 && empty != static_cast<std::ptrdiff_t>(text.size())) {
      error_at_field(index, kMandatoryFill);
      return false;
    }
  }
  if (!has_correct_check_digit(index)) {
    error_at_field(index, kCheckDigit);
    return false;
  }
  return true;
}

/// Go from a field to the next one.
/// @param index      The field.
/// @param automatic  True for the keys that can also send the data.
void Terminal5250::advance(int index, bool automatic) {
  const InputField5250& field = screen_.fields()[screen_.first_segment(index)];
  forget_position();
  if (automatic && field.control_word(fcw::kForwardEdge)) {
    request(aid::kForwardEdge);
    return;
  }
  if (automatic && field.has(ffw::kAutoEnter)) {
    request(aid::kEnter);
    return;
  }
  const auto target = field.control_word(fcw::kProgression);
  if (target && *target != 0 && screen_.header().first_field == 0) {
    const int next = screen_.field_from_number(*target);
    if (next >= 0 && screen_.can_enter(next)) {
      const InputField5250& to = screen_.fields()[next];
      screen_.set_cursor(to.control ? *to.control->cursor_position(false) : to.start);
      return;
    }
  }
  screen_.tab();
}

/// Move the characters of a field to its end and write the sign.
/// @param index     The first part of the field.
/// @param count     The number of characters before the cursor.
/// @param negative  True for a negative number.
void Terminal5250::adjust(int index, int count, bool negative) {
  const InputField5250& field = screen_.fields()[index];
  const std::vector<int> positions = screen_.field_positions(index);
  const int length = static_cast<int>(positions.size()) - field.is_signed();
  if (field.right_adjust()) {
    const std::uint8_t fill = field.adjust() == Adjust5250::RightZero ? kZero : kBlank;
    for (int i = length - 1; i >= 0; --i) {
      const int from = i - (length - count);
      screen_.put_code(positions[i], from >= 0 ? screen_.code_at(positions[from]) : 0);
    }
    // The cursor can skip positions, so the characters can also start with nulls.
    for (int i = 0; i < length && screen_.code_at(positions[i]) == 0; ++i) {
      screen_.put_code(positions[i], fill);
    }
  }
  if (field.is_signed()) {
    screen_.put_code(positions.back(), negative ? kMinus : 0);
  } else if (negative) {
    // A field for numbers only has the sign in the zone of its last digit.
    constexpr std::uint8_t kNegativeZone = 0xd0;
    const std::uint8_t last = screen_.code_at(positions.back());
    screen_.put_code(positions.back(), static_cast<std::uint8_t>((last & 0x0f) | kNegativeZone));
  }
}

/// Do Field Exit, Field Plus or Field Minus.
void Terminal5250::field_exit(Key key) {
  const int index = editable_field();
  if (index < 0) {
    return;
  }
  const InputField5250& field = screen_.fields()[index];
  const bool negative = key == Key::FieldMinus;
  const std::vector<int> positions = screen_.field_positions(index);
  const int length = static_cast<int>(positions.size()) - field.is_signed();
  const int place = static_cast<int>(std::ranges::find(positions, screen_.cursor()) - positions.begin());
  const int count = exit_required_ ? length : std::min(place, length);
  if (field.input_output()) {
    show_error(kDeviceField);
    return;
  }
  if (field.has(ffw::kMandatoryEnter) && !field.modified()) {
    show_error(kMustEnterData);
    return;
  }
  if (field.adjust() == Adjust5250::MandatoryFill && count != 0 && count < length) {
    error_at_field(index, kFieldNotFull);
    return;
  }
  if (negative && !field.is_signed()) {
    if (field.shift() != Shift5250::NumericOnly) {
      show_error(kMinusNotValid);
      return;
    }
    // The character that gets the sign must be a digit. An empty position
    // is also correct. It then becomes a negative zero.
    const bool from_text = count == length || (field.right_adjust() && count > 0);
    const std::uint8_t code = screen_.code_at(positions[from_text ? count - 1 : count]);
    const bool empty = !from_text && (code == 0 || field.right_adjust());
    if (!is_digit_code(code) && !empty) {
      show_error(kLastNotDigit);
      return;
    }
  }
  if (screen_.double_byte_use() != DoubleByteUse::None) {
    // The text stays at its place. Its characters can have two bytes.
    if (!exit_required_) {
      screen_.erase_to_end_of_field();
    }
  } else {
    for (int i = count; i < length; ++i) {
      screen_.put_code(positions[i], 0);
    }
    adjust(index, count, negative);
  }
  screen_.mark_field(index, true);
  active_field_ = field.start;
  if (can_leave(index)) {
    advance(index, true);
  }
}

/// Fill the field from the cursor with the duplicate character.
void Terminal5250::duplicate() {
  const int index = editable_field();
  if (index < 0) {
    return;
  }
  if (!screen_.fields()[index].has(ffw::kDuplicate)) {
    show_error(kNoDuplicate);
    return;
  }
  bool after_cursor = false;
  const std::vector<CellPart> parts = screen_.cell_parts();
  for (const int position : screen_.field_positions(index)) {
    after_cursor = after_cursor || position == screen_.cursor();
    if (after_cursor && parts[position] == CellPart::Left) {
      screen_.put_code(position, 0);
    } else if (after_cursor && parts[position] != CellPart::ShiftOut && parts[position] != CellPart::ShiftIn) {
      screen_.put_code(position, kDuplicate);
    }
  }
  screen_.mark_field(index, true);
  advance(index, true);
}

/// Write a character that is correct for the field of the cursor.
void Terminal5250::insert_code(std::uint8_t code) {
  const int index = screen_.first_segment(screen_.find_field(screen_.cursor()));
  const InputField5250& field = screen_.fields()[index];
  active_field_ = field.start;
  use_put_result(index, screen_.put_character(code));
}

/// Continue after a character that the user typed.
/// @param index   The first part of its field.
/// @param result  The result of the screen.
void Terminal5250::use_put_result(int index, PutResult5250 result) {
  const InputField5250& field = screen_.fields()[index];
  switch (result) {
    case PutResult5250::Done: break;
    case PutResult5250::NoSpace:
      screen_.set_insert_mode(false);
      show_error(kNoSpace);
      break;
    case PutResult5250::WrongSet: show_error(kWrongSet); break;
    case PutResult5250::Unknown: show_error(kUnknownCharacter); break;
    case PutResult5250::LastPosition:
      // The user selects the sign and moves the text with a field exit key.
      if (field.has(ffw::kFieldExitRequired) || field.right_adjust()) {
        exit_required_ = true;
        break;
      }
      if (can_leave(index)) {
        advance(index, true);
      }
      break;
  }
}

void Terminal5250::type(char32_t character) {
  if (state_ == State::SystemRequest) {
    const auto code = options_.codepage->from_unicode(character);
    Bytes& text = system_request_.text;
    int& at = system_request_.at;
    if (code && at < screen_.columns() - 2) {
      if (at < static_cast<int>(text.size())) {
        text[at] = *code;
      } else {
        text.push_back(*code);
      }
      ++at;
      show_system_request();
    }
    return;
  }
  if (locked_ || has_error()) {
    return;
  }
  first_event_.reset();
  const int at_cursor = screen_.find_field(screen_.cursor());
  if (at_cursor >= 0 && screen_.fields()[at_cursor].control) {
    const auto control = screen_.fields()[at_cursor].control;
    if (!use_event(at_cursor, control->type_character(character, screen_.cursor(), *options_.codepage))) {
      show_error(kProtected);
    }
    update_controls();
    return;
  }
  const int index = editable_field();
  if (index < 0) {
    return;
  }
  const InputField5250& field = screen_.fields()[index];
  if (field.has(ffw::kMonocase)) {
    character = to_capital(character);
  }
  // The screen finds the code of a two-byte character.
  const bool double_byte = options_.codepage->double_byte() != nullptr;
  int error = double_byte || options_.codepage->from_unicode(character) ? check_character(field, character)
                                                                        : kUnknownCharacter;
  if (error == 0 && screen_.is_sign_position(screen_.cursor())) {
    error = kSignPosition;
  } else if (error == 0 && exit_required_) {
    error = kFieldExitRequired;
  }
  if (error != 0) {
    show_error(error);
    return;
  }
  active_field_ = field.start;
  use_put_result(screen_.first_segment(index), screen_.put_unicode(character));
  update_controls();
}

// ---------------------------------------------------------------------------
// Keys

void Terminal5250::key(Key key) {
  first_event_.reset();
  switch (key) {
    case Key::Attention: send({}, Opcode5250::None, record_flag::kAttention); return;
    case Key::TestRequest: send({}, Opcode5250::None, record_flag::kTestRequest); return;
    case Key::SysReq:
      if (state_ != State::SystemRequest) {
        open_system_request();
      }
      return;
    case Key::Reset:
      reset_key();
      update_controls();
      return;
    default: break;
  }
  if (state_ == State::SystemRequest) {
    system_request_key(key);
    return;
  }
  if (state_ == State::Error && key == Key::Help) {
    // Send the four digits of the error line in two bytes.
    const auto& line = screen_.line();
    const auto digit = [&line](std::size_t at) { return at < line.size() ? line[at].code & 0x0f : 0; };
    send({static_cast<std::uint8_t>(digit(1) << 4 | digit(2)), static_cast<std::uint8_t>(digit(3) << 4 | digit(4))},
         Opcode5250::None, record_flag::kHelp);
    state_ = State::ErrorHelp;
    return;
  }
  if (locked_ || has_error()) {
    return;
  }

  const int index = screen_.find_field(screen_.cursor());
  if (const auto steps = screen_.steps_of(key)) {
    if (steps->position && *steps->position != screen_.cursor() && (index < 0 || can_leave(index))) {
      screen_.set_cursor(*steps->position);
      forget_position();
    }
    for (int i = 0; i < steps->count; ++i) {
      this->key(steps->key);
    }
    update_controls();
    return;
  }
  const auto control = index >= 0 ? screen_.fields()[index].control : nullptr;
  if (!control || !use_event(index, control->key(key, screen_.cursor()))) {
    if (const std::uint8_t aid = aid_of(key); aid != 0) {
      request(aid);
    } else {
      edit_key(key);
    }
  }
  update_controls();
}

/// Do a key that changes only the screen.
void Terminal5250::edit_key(Key key) {
  const int field = screen_.find_field(screen_.cursor());
  const bool in_control = field >= 0 && screen_.fields()[field].control;
  switch (key) {
    case Key::Up:
    case Key::Down:
    case Key::Left:
    case Key::Right: arrow_key(key); break;
    case Key::Home:
      if (screen_.cursor() == screen_.home_position()) {
        request(aid::kRecordBackspace);
      } else if (field < 0 || can_leave(field)) {
        screen_.home();
        forget_position();
      }
      break;
    case Key::Tab: tab_key(); break;
    case Key::BackTab: back_tab_key(); break;
    case Key::NewLine:
      if (field < 0 || can_leave(field)) {
        screen_.new_line();
        forget_position();
      }
      break;
    case Key::Insert:
      if (screen_.insert_mode() || in_control || editable_field() >= 0) {
        screen_.set_insert_mode(!screen_.insert_mode());
      }
      break;
    case Key::EraseInput:
      screen_.erase_input();
      for (int i = 0; i < static_cast<int>(screen_.fields().size()); ++i) {
        const InputField5250& entry = screen_.fields()[i];
        if (entry.control && entry.modified()) {
          entry.control->erase();
          screen_.draw_control(i);
        }
      }
      forget_position();
      break;
    case Key::Delete:
    case Key::Backspace:
    case Key::EraseEndOfField:
      if (in_control) {
        arrow_key(Key::Left);
      } else if (const int index = editable_field(); index >= 0) {
        if (screen_.fields()[index].input_output()) {
          show_error(kDeviceField);
          break;
        }
        // After the last character, the cursor is on it and not behind it.
        if (key == Key::Backspace && !std::exchange(exit_required_, false)) {
          if (screen_.cursor() == screen_.fields()[index].start) {
            break;
          }
          if (options_.codepage->double_byte() != nullptr) {
            screen_.backspace();
            break;
          }
          screen_.set_cursor(screen_.previous_in_field(screen_.cursor()));
        }
        exit_required_ = false;
        if (screen_.is_sign_position(screen_.cursor())) {
          show_error(kSignPosition);
        } else if (key == Key::EraseEndOfField) {
          screen_.erase_to_end_of_field();
        } else {
          screen_.delete_at_cursor();
        }
        active_field_ = screen_.fields()[index].start;
      }
      break;
    case Key::FieldExit:
    case Key::FieldPlus:
    case Key::FieldMinus:
      if (in_control) {
        advance(field, false);
      } else {
        field_exit(key);
      }
      break;
    case Key::Duplicate: duplicate(); break;
    case Key::FieldMark:
      if (const int index = editable_field(); index >= 0) {
        if (screen_.fields()[index].has(ffw::kDuplicate)) {
          insert_code(kFieldMark);
        } else {
          show_error(kNoDuplicate);
        }
      }
      break;
    case Key::CursorSelect: select_with_pen(screen_.cursor()); break;
    default: break;
  }
}

/// Move the cursor by one position.
void Terminal5250::arrow_key(Key key) {
  const int before = screen_.cursor(), index = screen_.find_field(before);
  const int rows = (key == Key::Down) - (key == Key::Up), columns = (key == Key::Right) - (key == Key::Left);
  screen_.step_cursor(rows, columns);
  const int after = screen_.cursor(), target = screen_.find_field(after);
  const bool leaves = index >= 0 && (target < 0 || screen_.first_segment(target) != screen_.first_segment(index));
  if (leaves && !screen_.fields()[index].control) {
    screen_.set_cursor(before);
    if (!can_leave(index)) {
      return;
    }
    screen_.set_cursor(after);
    active_field_ = -1;
  }
  exit_required_ = false;
  if (target >= 0 && screen_.fields()[target].control) {
    screen_.set_cursor(screen_.fields()[target].control->snap(after));
  }
}

void Terminal5250::tab_key() {
  const int index = screen_.find_field(screen_.cursor());
  if (index >= 0 && !can_leave(index)) {
    return;
  }
  if (index >= 0) {
    advance(index, false);
  } else {
    screen_.tab();
  }
}

void Terminal5250::back_tab_key() {
  const int index = screen_.find_field(screen_.cursor());
  if (index >= 0) {
    const int first = screen_.first_segment(index);
    const bool at_start = screen_.fields()[index].control || screen_.cursor() == screen_.fields()[first].start;
    // The first press goes to the start of the field and does not leave it.
    if (at_start && !can_leave(index)) {
      return;
    }
    if (at_start) {
      forget_position();
    }
    exit_required_ = false;
    // Find the field that sends the cursor to this field.
    const int number = screen_.number_of_field(first);
    const auto& fields = screen_.fields();
    const auto before = std::ranges::find_if(fields, [&](const InputField5250& field) {
      return field.control_word(fcw::kProgression) == number && !field.bypass();
    });
    if (at_start && before != fields.end() && screen_.header().first_field == 0) {
      screen_.set_cursor(before->start);
      return;
    }
  }
  screen_.back_tab();
}

/// Select a field as a light pen does.
void Terminal5250::select_with_pen(int position) {
  constexpr std::uint8_t kFree = 0x6f, kSelected = 0x6e, kSendsData = 0x06;
  const int index = screen_.find_field(position);
  if (index < 0) {
    show_error(kProtected);
    return;
  }
  if (screen_.fields()[index].bypass() || !screen_.fields()[index].pen()) {
    show_error(kNoSelection);
    return;
  }
  const InputField5250& field = screen_.fields()[index];
  const std::uint8_t sign = screen_.code_at(field.start);
  if (sign == kFree || sign == kSelected) {
    screen_.put_code(field.start, sign == kFree ? kSelected : kFree);
  }
  screen_.mark_field(index, true);
  if (field.control_word(fcw::kPen) == kSendsData || field.has(ffw::kAutoEnter)) {
    request(aid::kPenAutoEnter);
  }
}

// ---------------------------------------------------------------------------
// Controls and the mouse

/// Do what a control wants after a key or a mouse event.
/// @param index  The field of the control.
/// @param event  The event.
/// @return False if the terminal must do the usual function.
bool Terminal5250::use_event(int index, const ControlEvent& event) {
  if (event.cursor) {
    screen_.set_cursor(*event.cursor);
  }
  if (event.changed) {
    screen_.mark_field(index, true);
  }
  if (event.handled) {
    forget_position();
    screen_.draw_control(index);
  }
  if (event.error != 0) {
    show_error(event.error);
  } else if (event.aid != 0) {
    request(event.aid, true);
  }
  return event.handled;
}

/// Draw the controls that the cursor entered or left.
void Terminal5250::update_controls() {
  const int cursor = in_system_request() ? drawn_cursor_ : screen_.cursor();
  const int before = std::exchange(drawn_cursor_, cursor);
  for (int i = 0; i < static_cast<int>(screen_.fields().size()); ++i) {
    const auto& control = screen_.fields()[i].control;
    if (control && before != cursor && (control->contains(before) || control->contains(cursor))) {
      screen_.draw_control(i);
    }
  }
}

/// Return the function of a mouse event from the host, or nullptr.
const MouseButton5250* Terminal5250::find_button(std::uint8_t event) const {
  const auto found = std::ranges::find(buttons_, event, &MouseButton5250::first);
  return found == buttons_.end() ? nullptr : &*found;
}

/// Send the code of a mouse event.
void Terminal5250::button_event(const MouseButton5250& button, int position) {
  const bool with_data = sends_data(button.aid);
  if (with_data && !can_send()) {
    return;
  }
  if (button.moves_cursor()) {
    screen_.set_cursor(position);
  }
  request(Request{button.aid, with_data});
  update_controls();
}

/// Return true if a position is in the field of the cursor.
bool Terminal5250::in_same_field(int position) const {
  const int here = screen_.find_field(screen_.cursor()), there = screen_.find_field(position);
  return here >= 0 && there >= 0 && screen_.first_segment(here) == screen_.first_segment(there);
}

void Terminal5250::move_to(int position) {
  const int old = screen_.find_field(screen_.cursor());
  if (!in_same_field(position)) {
    if (old >= 0 && !screen_.fields()[old].control && !can_leave(old)) {
      return;
    }
    active_field_ = -1;
  }
  exit_required_ = false;
  screen_.set_cursor(position);
  update_controls();
}

/// Do the usual function of the left button.
void Terminal5250::press(int position) {
  const auto& fields = screen_.fields();
  const int index = screen_.find_field(position);
  const int old = screen_.find_field(screen_.cursor());
  const bool same = in_same_field(position);
  if (old >= 0 && !same && !fields[old].control && !can_leave(old)) {
    return;
  }
  if (index >= 0 && fields[index].control) {
    const auto control = fields[index].control;
    if (use_event(index, control->press(position, screen_.cursor()))) {
      press_position_ = position;
      return;
    }
  }
  if (index >= 0 && !fields[index].bypass() && !fields[index].control) {
    if (const auto aid = fields[index].control_word(fcw::kPointer)) {
      screen_.set_cursor(position);
      request(*aid);
      return;
    }
    if (fields[index].pen()) {
      select_with_pen(position);
      return;
    }
  }
  if (const MouseButton5250* button = find_button(1)) {
    if (button->two_events()) {
      first_event_ = {*button, position};
    } else {
      button_event(*button, position);
    }
    return;
  }
  for (const InputField5250& field : fields) {
    if (field.control && field.control->cancel_aid() != 0) {
      const std::uint8_t aid = field.control->cancel_aid();
      screen_.set_cursor(position);
      request(aid);
      return;
    }
  }
  if (!same) {
    active_field_ = -1;
  }
  exit_required_ = false;
  screen_.set_cursor(position);
}

void Terminal5250::mouse(const MouseEvent& event) {
  constexpr int kActions = 3, kShifted = 9;
  constexpr std::uint8_t kLeftDoubleClick = 3;
  auto number = static_cast<std::uint8_t>(static_cast<int>(event.button) * kActions + static_cast<int>(event.action) + 1 +
                                          (event.shift ? kShifted : 0));
  if (number == kLeftDoubleClick && find_button(number) == nullptr) {
    number = 1;  // Without its own function, it is one more press.
  }
  if (event.position < 0 || event.position >= screen_.size() || state_ == State::SystemRequest ||
      state_ == State::ErrorHelp) {
    return;
  }
  const bool is_press = number == 1, is_release = number == 2;
  if (state_ == State::Error) {
    if (is_press && event.position / screen_.columns() == screen_.line_start() / screen_.columns()) {
      key(Key::Reset);
    }
    return;
  }
  const MouseButton5250* button = find_button(number);
  if (locked_) {
    if (button != nullptr && !button->two_events() && button->waits_for_unlock()) {
      waiting_event_ = {*button, event.position};
    }
    return;
  }
  if (first_event_ && first_event_->first.second == number) {
    const auto [first, position] = *std::exchange(first_event_, std::nullopt);
    const bool with_data = sends_data(first.aid);
    if (!with_data || can_send()) {
      if (first.moves_cursor()) {
        screen_.set_cursor(event.position);
      }
      request(Request{aid::kMouseTwoEvents, with_data, first.aid, position});
    }
  } else if (is_press) {
    press_position_ = -1;
    press(event.position);
  } else if (is_release && press_position_ >= 0 && press_position_ != event.position) {
    const int index = screen_.find_field(press_position_);
    if (index >= 0 && screen_.fields()[index].control) {
      const auto control = screen_.fields()[index].control;
      use_event(index, control->drag(std::exchange(press_position_, -1), event.position));
    }
  } else if (button != nullptr && button->two_events()) {
    first_event_ = {*button, event.position};
  } else if (button != nullptr) {
    button_event(*button, event.position);
  }
  update_controls();
}

}  // namespace openpcomm
