// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen_vt.h"

#include <algorithm>
#include <new>

#include "openpcomm/utf8.h"
#include "vt_engine.h"

namespace openpcomm {

namespace {

// The VT code returns colors as red, green and blue. These two values are
// for text without a color from the host. They change to the colors that
// the user can select. They are near white and near black, because the host
// can ask for them.
constexpr std::uint32_t kDefaultForeground = 0xfdfcfb, kDefaultBackground = 0x010203;

// The size of a cell for the graphics. It is the one of a VT340, which has
// 800 by 480 pixels.
constexpr int kCellWidth = 10, kCellHeight = 20;

constexpr VtMachine kMachines[] = {
    {"VT52", "vt52", VtKeyboard::Level::Vt52},    {"VT100", "vt100", VtKeyboard::Level::Vt100},
    {"VT102", "vt102", VtKeyboard::Level::Vt100}, {"VT220", "vt220", VtKeyboard::Level::Vt200},
    {"VT320", "vt320", VtKeyboard::Level::Vt200}, {"VT340", "vt340", VtKeyboard::Level::Vt200},
    {"VT420", "vt420", VtKeyboard::Level::Vt200}, {"VT525", "vt525", VtKeyboard::Level::Vt200},
    {"xterm", "xterm", VtKeyboard::Level::Vt200, true},
    {"ANSI", "ansi-bbs", VtKeyboard::Level::Vt200, true, true},
};

/// Change a color of the VT code.
/// @param rgb  Red, green and blue.
Color color_of(std::uint32_t rgb) {
  return rgb == kDefaultForeground   ? Color::InputNormal
         : rgb == kDefaultBackground ? Color::Neutral
                                     : rgb_color(rgb);
}

/// Call a function of the VT code until it has no more bytes.
/// @param read  The function. It gets a buffer and its size.
template <typename Read>
std::string read_all(Read read) {
  std::string out;
  char buffer[512];
  for (int count; (count = read(buffer, static_cast<int>(sizeof buffer))) > 0;) {
    out.append(buffer, static_cast<std::size_t>(count));
  }
  return out;
}

Bytes to_bytes(const std::string& text) { return Bytes(text.begin(), text.end()); }

}  // namespace

std::span<const VtMachine> VtMachine::all() { return kMachines; }

const VtMachine& VtMachine::find(const std::string& name) {
  const auto by_name = [](const std::string& wanted) {
    return std::ranges::find_if(kMachines, [&](const VtMachine& item) { return item.name == wanted; });
  };
  const auto found = by_name(name);
  return found == std::end(kMachines) ? *by_name("VT220") : *found;
}

void ScreenVt::Deleter::operator()(dmc_vt* vt) const { dmc_vt_free(vt); }

ScreenVt::ScreenVt(Options options)
    : Screen(options.size.rows, options.size.columns),
      options_(std::move(options)),
      machine_(VtMachine::find(options_.machine)) {
  reset();
}

ScreenVt::~ScreenVt() = default;

void ScreenVt::reset() {
  const ScreenSize size = options_.size;
  vt_.reset(dmc_vt_new(size.columns, size.rows, options_.history));
  if (vt_ == nullptr) {
    throw std::bad_alloc();
  }
  dmc_vt_set_theme(vt_.get(), kDefaultForeground, kDefaultBackground, kDefaultForeground, nullptr);
  dmc_vt_set_cell_pixels(vt_.get(), kCellWidth, kCellHeight);
  // On a terminal that is not from DEC, a bold color is a bright color.
  dmc_vt_set_bold_bright(vt_.get(), machine_.own_keys);
  dmc_vt_set_profile(vt_.get(), machine_.engine_id);
  dmc_vt_set_local_editing(vt_.get(), options_.local_editing);
  const bool eight_bit = options_.encoding == VtEncoding::Ascii || options_.encoding == VtEncoding::DecMultinational;
  dmc_vt_set_charset(vt_.get(), eight_bit ? DMC_CHARSET_LATIN1 : DMC_CHARSET_UTF8);
  vt_engine_set_answerback(vt_.get(), options_.answerback.c_str());
  scrolled_ = 0;
  machine_rows_ = dmc_vt_requested_rows(vt_.get());
  set_size(size.rows, size.columns);
}

// ---------------------------------------------------------------------------
// Data from the host

/// Return true if the encoding is a set that the VT code does not know.
bool ScreenVt::uses_iso_set() const {
  return !machine_.own_characters &&
         (options_.encoding == VtEncoding::Latin1 || options_.encoding == VtEncoding::Latin9);
}

void ScreenVt::write(ByteView data) {
  if (!uses_iso_set()) {
    feed(data);
    return;
  }
  // The VT code does not know these sets, thus it gets UTF-8. The 8-bit
  // controls are the same characters in the two sets.
  std::string text;
  for (const std::uint8_t byte : data) {
    append_utf8(text, vt_decode(options_.encoding, byte));
  }
  feed(to_bytes(text));
}

/// Give bytes to the VT code.
void ScreenVt::feed(ByteView data) {
  const int before = history();
  // A command can change the size of the screen or the encoding. The bytes
  // after it must find the new state, and these characters end all commands
  // that do this.
  constexpr std::string_view kSizeCommands = "hltpc|@";
  while (!data.empty()) {
    const auto end = std::ranges::find_first_of(data, kSizeCommands);
    const std::size_t count = std::min<std::size_t>(end - data.begin() + 1, data.size());
    dmc_vt_feed(vt_.get(), reinterpret_cast<const char*>(data.data()), static_cast<int>(count));
    data = data.subspan(count);
    follow_size();
    if (uses_iso_set() && vt_engine_charset(vt_.get()) != DMC_CHARSET_UTF8) {
      dmc_vt_set_charset(vt_.get(), DMC_CHARSET_UTF8);  // The text stays UTF-8.
    }
  }
  if (scrolled_ > 0) {
    // Keep the rows that the user reads at their place.
    scrolled_ = std::clamp(scrolled_ + history() - before, 0, history());
  }
  follow_cursor();
}

/// Use the position of the cursor of the VT code.
void ScreenVt::follow_cursor() {
  set_cursor(dmc_vt_cursor_row(vt_.get()) * columns() + dmc_vt_cursor_col(vt_.get()));
}

/// Use the size that the host selected.
void ScreenVt::follow_size() {
  const int wanted_rows = dmc_vt_requested_rows(vt_.get()), wanted_columns = dmc_vt_requested_cols(vt_.get());
  // The VT code asks for 25 rows for a PC terminal. The user selects the rows,
  // thus only a different number comes from the host.
  const ScreenSize size = {wanted_rows == 0               ? rows()
                           : wanted_rows == machine_rows_ ? options_.size.rows
                                                          : std::clamp(wanted_rows, 1, 144),
                           wanted_columns == 0 ? columns() : wanted_columns};
  if (size != screen_size()) {
    dmc_vt_resize(vt_.get(), size.columns, size.rows);
    set_size(size.rows, size.columns);
  }
}

Bytes ScreenVt::take_replies() {
  const std::string text = read_all([this](char* buffer, int size) { return dmc_vt_reply(vt_.get(), buffer, size); });
  if (!uses_iso_set()) {
    return to_bytes(text);
  }
  // A block of the screen is in UTF-8 here, refer to write(). A single byte
  // from 80 to 9F is an 8-bit control, which has the same code in all sets.
  constexpr std::uint8_t kSubstitute = 0x1a;
  Bytes out;
  for (std::string_view rest = text; !rest.empty();) {
    const char32_t character = take_utf8(rest);
    const auto data = character < 0xa0 ? Bytes{static_cast<std::uint8_t>(character)}
                                       : vt_encode(options_.encoding, character).value_or(Bytes{kSubstitute});
    out.insert(out.end(), data.begin(), data.end());
  }
  return out;
}

// ---------------------------------------------------------------------------
// The view

void ScreenVt::render(std::span<DisplayCell> cells) const {
  auto out = cells.begin();
  for (int row = 0; row < rows(); ++row) {
    const int source = row - scrolled_;
    const auto line = static_cast<LineSize>(dmc_vt_line_size(vt_.get(), source));
    for (int column = 0; column < columns(); ++column, ++out) {
      dmc_cell cell;
      dmc_vt_cell(vt_.get(), source, column, &cell);
      const auto has = [&cell](int flag) { return (cell.flags & flag) != 0; };
      *out = DisplayCell{};
      // A no-break space looks like a space.
      out->character = cell.ch == 0 || cell.ch == 0xa0 || has(DMC_CELL_INVISIBLE) ? U' ' : cell.ch;
      out->foreground = color_of(cell.fg);
      out->background = color_of(cell.bg);
      out->underline = has(DMC_CELL_UNDERLINE | DMC_CELL_DOUBLE_UNDERLINE | DMC_CELL_CURLY_UNDERLINE);
      out->strike = has(DMC_CELL_STRIKE);
      out->blink = has(DMC_CELL_BLINK);
      out->bold = has(DMC_CELL_BOLD);
      out->italic = has(DMC_CELL_ITALIC);
      out->bitmap = has(DMC_CELL_GLYPH) && !has(DMC_CELL_INVISIBLE) &&
                    (options_.bitmap_font || vt_engine_is_loaded(vt_.get(), cell.ch));
      out->wide = has(DMC_CELL_WIDE);
      out->line = line;
      out->picture = has(DMC_CELL_IMAGE) ? picture_number(source, column) : 0;
    }
  }
}

/// Return the number for the graphics of a cell. It is not 0.
/// @param row     The row in the VT code. It is negative for an old row.
/// @param column  The column.
std::uint32_t ScreenVt::picture_number(int row, int column) const {
  dmc_image image{};
  dmc_vt_cell_image(vt_.get(), row, column, &image);
  // Each picture has its own ID, and each part of it has its own place.
  constexpr std::uint32_t kFactor = 0x01000193;
  return ((image.id * kFactor ^ static_cast<std::uint32_t>(image.ty)) * kFactor ^
          static_cast<std::uint32_t>(image.tx)) | 1U << 31;
}

CellPicture ScreenVt::picture(int position) const {
  CellPicture out(kCellWidth, kCellHeight);
  dmc_image image{};
  const std::uint32_t* const pixels =
      dmc_vt_cell_image(vt_.get(), position / columns() - scrolled_, position % columns(), &image);
  if (pixels == nullptr) {
    return out;
  }
  for (int row = 0; row < out.rows; ++row) {
    const int y = image.ty * image.cell_height + row * image.cell_height / out.rows;
    for (int column = 0; column < out.columns; ++column) {
      const int x = image.tx * image.cell_width + column * image.cell_width / out.columns;
      if (x < image.width && y < image.height) {
        // The highest byte is the opacity. Only full pixels show.
        const std::uint32_t pixel = pixels[static_cast<std::size_t>(y) * image.width + x];
        out.at(column, row) = (pixel >> 31) != 0 ? color_of(pixel & 0xffffff) : kPaper;
      }
    }
  }
  return out;
}

bool ScreenVt::cursor_visible() const { return scrolled_ == 0 && dmc_vt_cursor_visible(vt_.get()) != 0; }

int ScreenVt::history() const { return dmc_vt_history(vt_.get()); }

void ScreenVt::scroll(int rows) { scrolled_ = std::clamp(scrolled_ + rows, 0, history()); }

ScreenSize ScreenVt::bitmap_size(char32_t character) const {
  ScreenSize out{0, 0};
  if (!dmc_vt_glyph(vt_.get(), character, &out.columns, &out.rows)) {
    out = {0, 0};
  }
  return out;
}

std::uint32_t ScreenVt::bitmap_row(char32_t character, int row) const {
  return dmc_vt_glyph_row(vt_.get(), character, row);
}

// ---------------------------------------------------------------------------
// The keyboard and the mouse

bool ScreenVt::wants_marked_paste() const { return dmc_vt_bracketed_paste(vt_.get()) != 0; }

VtKeyboard::Modes ScreenVt::key_modes() const {
  const vt_key_modes modes = vt_engine_key_modes(vt_.get());
  VtKeyboard::Modes out;
  out.level = modes.vt52 ? VtKeyboard::Level::Vt52 : machine_.level;
  out.eight_bit_controls = modes.eight_bit;
  out.application_cursor = modes.application_cursor;
  out.application_keypad = modes.application_keypad;
  out.new_line = modes.new_line;
  return out;
}

Bytes ScreenVt::key(Key key) const {
  struct Item {
    Key key;
    int code;
  };
  static constexpr Item kOwnKeys[] = {
      {Key::Up, DMC_KEY_UP},           {Key::Down, DMC_KEY_DOWN},           {Key::Right, DMC_KEY_RIGHT},
      {Key::Left, DMC_KEY_LEFT},       {Key::Find, DMC_KEY_HOME},           {Key::Select, DMC_KEY_END},
      {Key::Insert, DMC_KEY_INSERT},   {Key::PreviousScreen, DMC_KEY_PGUP}, {Key::NextScreen, DMC_KEY_PGDN},
      {Key::Delete, DMC_KEY_DELETE},   {Key::BackTab, DMC_KEY_BACKTAB},     {Key::KeypadPf1, DMC_KEY_F1},
      {Key::KeypadPf2, DMC_KEY_F2},    {Key::KeypadPf3, DMC_KEY_F3},        {Key::KeypadPf4, DMC_KEY_F4},
  };
  static constexpr int kFunctionKeys[] = {
      DMC_KEY_F1,  DMC_KEY_F2,  DMC_KEY_F3,  DMC_KEY_F4,  DMC_KEY_F5,  DMC_KEY_F6,  DMC_KEY_F7,
      DMC_KEY_F8,  DMC_KEY_F9,  DMC_KEY_F10, DMC_KEY_F11, DMC_KEY_F12, DMC_KEY_F13, DMC_KEY_F14,
      DMC_KEY_F15, DMC_KEY_F16, DMC_KEY_F17, DMC_KEY_F18, DMC_KEY_F19, DMC_KEY_F20};
  const auto from = [key](Key first) { return static_cast<int>(key) - static_cast<int>(first); };

  int code = 0, modifiers = 0;
  if (key >= Key::UserF1 && key <= Key::UserF20) {
    // Only a VT220 and later terminals have texts for the keys from F6.
    const int place = from(Key::UserF1);
    if (place >= 5 && key_modes().level == VtKeyboard::Level::Vt200) {
      code = kFunctionKeys[place];
      modifiers = DMC_MOD_SHIFT;
    }
  } else if (machine_.own_keys) {
    if (key >= Key::F1 && key <= Key::F20) {
      code = kFunctionKeys[from(Key::F1)];
    } else if (const auto found = std::ranges::find(kOwnKeys, key, &Item::key); found != std::end(kOwnKeys)) {
      code = found->code;
    }
  }
  if (code == 0) {
    return {};
  }
  // The text of one key has a maximum of 256 bytes.
  char buffer[256];
  const int count = dmc_vt_key_mods(vt_.get(), code, modifiers, buffer, sizeof buffer);
  return Bytes(buffer, buffer + std::max(count, 0));
}

/// Return the encoding that the host uses now. It can change from and to
/// UTF-8.
VtEncoding ScreenVt::encoding() const {
  const bool was_utf8 = options_.encoding == VtEncoding::Utf8;
  const bool is_utf8 = vt_engine_charset(vt_.get()) == DMC_CHARSET_UTF8;
  return uses_iso_set() || is_utf8 == was_utf8 ? options_.encoding
         : is_utf8                     ? VtEncoding::Utf8
                                       : VtEncoding::DecMultinational;
}

std::optional<Bytes> ScreenVt::character(char32_t character) const {
  if (!machine_.own_characters) {
    return vt_encode(encoding(), character);
  }
  char buffer[16];
  const int count = dmc_vt_char_bytes(vt_.get(), character, 0, buffer, sizeof buffer);
  return count > 0 ? std::optional(Bytes(buffer, buffer + count)) : std::nullopt;
}

bool ScreenVt::wants_mouse() const { return scrolled_ == 0 && dmc_vt_mouse_wanted(vt_.get()) != 0; }

Bytes ScreenVt::mouse(const MouseEvent& event) const {
  // The codes of the buttons, in the order of MouseEvent::Button.
  constexpr int kButtons[] = {0, 2, 1, 64, 65};
  if (!wants_mouse()) {
    return {};
  }
  const int button = kButtons[static_cast<int>(event.button)];
  const bool press = event.action != MouseEvent::Action::Release;
  char buffer[32];
  const int count = dmc_vt_mouse(vt_.get(), button, event.position % columns(), event.position / columns(), press, 0,
                                 event.shift ? DMC_MOD_SHIFT : 0, buffer, sizeof buffer);
  return Bytes(buffer, buffer + std::max(count, 0));
}

// ---------------------------------------------------------------------------
// Local editing

bool ScreenVt::editing() const { return dmc_vt_editing(vt_.get()) != 0; }

bool ScreenVt::inserting() const { return vt_engine_is_inserting(vt_.get()) != 0; }

bool ScreenVt::edit_key(Key key) {
  struct Item {
    Key key;
    int function;
  };
  // The places of the functions on the keyboard of a VT340 in edit mode.
  static constexpr Item kFunctions[] = {
      {Key::EditMode, DMC_EDIT_SWITCH},           {Key::KeypadEnter, DMC_EDIT_TRANSMIT},
      {Key::Enter, DMC_EDIT_RETURN},              {Key::Tab, DMC_EDIT_TAB},
      {Key::KeypadPf1, DMC_EDIT_TAB},             {Key::BackTab, DMC_EDIT_BACKTAB},
      {Key::Up, DMC_EDIT_UP},                     {Key::Down, DMC_EDIT_DOWN},
      {Key::Left, DMC_EDIT_LEFT},                 {Key::Right, DMC_EDIT_RIGHT},
      {Key::Backspace, DMC_EDIT_BACKSPACE},       {Key::Find, DMC_EDIT_HOME},
      {Key::Insert, DMC_EDIT_INSERT_MODE},        {Key::KeypadPf2, DMC_EDIT_INSERT_LINE},
      {Key::KeypadPf3, DMC_EDIT_DELETE_LINE},     {Key::KeypadPf4, DMC_EDIT_DELETE_CHAR},
      {Key::Delete, DMC_EDIT_CLEAR_FIELD},        {Key::EraseInput, DMC_EDIT_CLEAR_PAGE},
  };
  const auto found = std::ranges::find(kFunctions, key, &Item::key);
  const bool used = found != std::end(kFunctions) && dmc_vt_edit_key(vt_.get(), found->function) != 0;
  follow_cursor();
  return used;
}

void ScreenVt::edit_character(char32_t character) {
  dmc_vt_edit_char(vt_.get(), character);
  follow_cursor();
}

bool ScreenVt::take_bell() { return dmc_vt_bells(vt_.get()) > 0; }

std::string ScreenVt::title() const { return dmc_vt_title(vt_.get()); }

std::string ScreenVt::take_printed() {
  return read_all([this](char* buffer, int size) { return dmc_vt_printed(vt_.get(), buffer, size); });
}

}  // namespace openpcomm
