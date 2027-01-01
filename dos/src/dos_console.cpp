// SPDX-License-Identifier: AGPL-3.0-only
#include "dos_console.h"

#include <dos.h>
#include <dpmi.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#include <thread>

namespace openpcomm::dos {

namespace {

// The program is flat, thus a real-mode address is also a pointer.
constexpr unsigned kTextMemory = 0xb8000;

/// Addresses in the data area of the BIOS.
enum BiosData : unsigned {
  kShiftState = 0x417,
  kShiftState2 = 0x418,
  kCrtcPort = 0x463,
  kTicks = 0x46c,
  kCellHeight = 0x485,
  kShiftState3 = 0x496,
};

/// Read a value of the BIOS data area.
template <typename Type>
Type bios(BiosData address) {
  return *reinterpret_cast<const volatile Type*>(static_cast<std::uintptr_t>(address));
}

/// Call an interrupt of the BIOS or of the mouse driver.
/// @param number  The number of the interrupt.
/// @param ax      The register AX. The other registers have the same names.
/// @return The registers after the call.
__dpmi_regs call(int number, unsigned ax, unsigned bx = 0, unsigned cx = 0, unsigned dx = 0) {
  __dpmi_regs registers{};
  registers.d.eax = ax;
  registers.d.ebx = bx;
  registers.d.ecx = cx;
  registers.d.edx = dx;
  __dpmi_int(number, &registers);
  return registers;
}

/// Write a register of the CRT controller.
void write_crtc(unsigned index, unsigned value) {
  const unsigned port = bios<std::uint16_t>(kCrtcPort);
  outportb(port, static_cast<unsigned char>(index));
  outportb(port + 1, static_cast<unsigned char>(value));
}

/// Return the keys that are down, for ModifierWatch.
unsigned modifier_state() {
  const unsigned state = bios<std::uint8_t>(kShiftState);
  const unsigned left = bios<std::uint8_t>(kShiftState2);
  const unsigned right = bios<std::uint8_t>(kShiftState3);
  return ((left & 0x01) != 0 ? ModifierWatch::kLeftControl : 0) |
         ((right & 0x04) != 0 ? ModifierWatch::kRightControl : 0) |
         ((left & 0x02) != 0 ? ModifierWatch::kAlt : 0) |
         // A Shift key or the right Alt key.
         ((state & 0x03) != 0 || (right & 0x08) != 0 ? ModifierWatch::kOther : 0);
}

/// Return true if the display has a VESA text mode.
bool has_vesa_mode(std::uint16_t number) {
  constexpr int kInfoSize = 256;
  int selector = 0;
  const int segment = __dpmi_allocate_dos_memory(kInfoSize / 16, &selector);
  if (segment < 0) {
    return false;
  }
  auto* info = reinterpret_cast<std::uint8_t*>(static_cast<std::uintptr_t>(segment) * 16);
  std::memset(info, 0, kInfoSize);
  __dpmi_regs registers{};
  registers.x.ax = 0x4f01;
  registers.x.cx = number;
  registers.x.es = static_cast<unsigned short>(segment);
  __dpmi_int(0x10, &registers);
  // Bit 0: the display can use the mode. Bit 4 is 0 for a text mode.
  const bool found = registers.x.ax == 0x004f && (info[0] & 0x11) == 0x01;
  __dpmi_free_dos_memory(selector);
  return found;
}

}  // namespace

bool DosConsole::has_vga() {
  const __dpmi_regs registers = call(0x10, 0x1a00);
  return registers.h.al == 0x1a && registers.h.bl == 0x08;
}

DosConsole::DosConsole() : Console(25, 80) {
  find_modes();
  has_mouse_ = call(0x33, 0).x.ax == 0xffff;
  set_mode(modes_.front());
}

DosConsole::~DosConsole() {
  nosound();
  call(0x10, 0x0003);
}

/// Make the list of the text modes that the display has.
void DosConsole::find_modes() {
  modes_ = {{25, 80, 3, 0}, {28, 80, 3, 0x11}, {50, 80, 3, 0x12}};
  constexpr TextMode kVesaModes[] = {
      {25, 132, 0x109, 0}, {43, 132, 0x10a, 0}, {50, 132, 0x10b, 0}, {60, 132, 0x10c, 0}};
  std::ranges::copy_if(kVesaModes, std::back_inserter(modes_),
                       [](const TextMode& mode) { return has_vesa_mode(mode.number); });
}

void DosConsole::select_size(int rows, int columns) {
  const TextMode& mode = best_mode(modes_, rows, columns);
  if (&mode != mode_) {
    set_mode(mode);
  }
}

/// Change the text mode.
void DosConsole::set_mode(const TextMode& mode) {
  mode_ = &mode;
  if (mode.number >= 0x100) {
    call(0x10, 0x4f02, mode.number);
  } else {
    call(0x10, mode.number);
  }
  if (mode.font != 0) {
    call(0x10, 0x1100u | mode.font);
  }
  // Bit 7 of an attribute is a bright background and not a blinking character.
  call(0x10, 0x1003);
  write_palette();
  surface().resize(mode.rows, mode.columns);
  shown_.clear();
  cursor_.reset();
  write_cursor();
  if (has_mouse_) {
    call(0x33, 0x07, 0, 0, static_cast<unsigned>(mode.columns * 8 - 1));
    call(0x33, 0x08, 0, 0, static_cast<unsigned>(mode.rows * 8 - 1));
  }
  pointer_ = mouse_cell_ = -1;
}

void DosConsole::set_palette(const Palette& palette) {
  if (palette != palette_) {
    palette_ = palette;
    write_palette();
  }
}

/// Write the 16 colors to the display.
void DosConsole::write_palette() {
  for (unsigned i = 0; i < palette_.size(); ++i) {
    // The BIOS gives these registers to the 16 colors of a text mode.
    const unsigned index = i >= 8 ? 0x30 + i : i == 6 ? 0x14 : i;
    const std::uint32_t rgb = palette_[i];
    // A register has 6 bits for each color.
    const unsigned red = rgb >> 18 & 0x3f, green = rgb >> 10 & 0x3f, blue = rgb >> 2 & 0x3f;
    call(0x10, 0x1010, index, green << 8 | blue, red << 8);
  }
}

/// Write the place and the shape of the text cursor to the display.
void DosConsole::write_cursor() {
  if (!cursor_) {
    write_crtc(0x0a, 0x20);
    return;
  }
  const unsigned height = std::max<unsigned>(bios<std::uint16_t>(kCellHeight), 8);
  const unsigned first = cursor_->shape == CursorShape::Underline   ? height - 2
                         : cursor_->shape == CursorShape::HalfBlock ? height / 2
                                                                    : 0;
  const unsigned place = static_cast<unsigned>(cursor_->row * surface().columns() + cursor_->column);
  write_crtc(0x0a, first);
  write_crtc(0x0b, height - 1);
  write_crtc(0x0e, place >> 8);
  write_crtc(0x0f, place & 0xff);
}

/// Write the cells that are different from the video memory.
void DosConsole::update_cells() {
  const std::vector<TextCell>& cells = surface().cells();
  auto* memory = reinterpret_cast<volatile std::uint16_t*>(static_cast<std::uintptr_t>(kTextMemory));
  const bool all = shown_.size() != cells.size();
  if (all) {
    shown_.resize(cells.size());
  }
  for (std::size_t i = 0; i < cells.size(); ++i) {
    TextCell cell = cells[i];
    if (static_cast<int>(i) == pointer_) {
      cell.attribute = static_cast<std::uint8_t>(cell.attribute ^ 0x77);
    }
    if (all || cell != shown_[i]) {
      shown_[i] = cell;
      memory[i] = std::bit_cast<std::uint16_t>(cell);
    }
  }
}

void DosConsole::present(std::optional<Cursor> cursor) {
  update_cells();
  if (cursor != cursor_) {
    cursor_ = cursor;
    write_cursor();
  }
}

// ---------------------------------------------------------------------------
// The events

std::optional<Event> DosConsole::next_event() {
  if (events_.empty()) {
    read_keyboard();
    if (has_mouse_) {
      read_mouse();
    }
  }
  if (events_.empty()) {
    return std::nullopt;
  }
  const Event event = events_.front();
  events_.pop_front();
  return event;
}

/// Read one key from the BIOS, if there is one.
void DosConsole::read_keyboard() {
  // Read the state first. The BIOS makes the character of Alt and a number
  // when the user releases the Alt key.
  const auto tap = modifiers_.update(modifier_state());
  constexpr unsigned kZeroFlag = 0x40;
  if ((call(0x16, 0x1100).x.flags & kZeroFlag) != 0) {
    if (tap) {
      events_.emplace_back(*tap);
    }
    return;
  }
  modifiers_.cancel();
  const unsigned state = bios<std::uint8_t>(kShiftState);
  const Modifiers keys{.shift = (state & 0x03) != 0, .control = (state & 0x04) != 0, .alt = (state & 0x08) != 0};
  events_.emplace_back(KeyPress::from_bios(call(0x16, 0x1000).x.ax, keys));
  if (pointer_ >= 0) {
    move_pointer(-1, 0);
  }
}

/// Show the mouse pointer in a cell. The row -1 hides it.
void DosConsole::move_pointer(int row, int column) {
  pointer_ = row < 0 ? -1 : row * surface().columns() + column;
  if (!shown_.empty()) {
    update_cells();
  }
}

/// Read the place and the buttons of the mouse.
void DosConsole::read_mouse() {
  const __dpmi_regs registers = call(0x33, 0x03);
  const int row = std::clamp(registers.x.dx / 8, 0, surface().rows() - 1);
  const int column = std::clamp(registers.x.cx / 8, 0, surface().columns() - 1);
  const int cell = row * surface().columns() + column;
  if (cell != mouse_cell_) {
    // The pointer shows after the first move.
    if (mouse_cell_ >= 0) {
      move_pointer(row, column);
    }
    mouse_cell_ = cell;
  }
  // The driver counts the clicks, thus it is sufficient to ask for them at
  // each tick of the clock.
  if (const auto tick = bios<std::uint32_t>(kTicks); tick != last_tick_) {
    last_tick_ = tick;
    read_buttons();
  }
}

/// Read the clicks after the last call.
void DosConsole::read_buttons() {
  using Button = MouseEvent::Button;
  using Action = MouseEvent::Action;
  const bool shift = (bios<std::uint8_t>(kShiftState) & 0x03) != 0;
  for (const Button button : {Button::Left, Button::Right, Button::Middle}) {
    for (const Action action : {Action::Press, Action::Release}) {
      const __dpmi_regs registers = call(0x33, action == Action::Press ? 0x05 : 0x06, static_cast<unsigned>(button));
      if (registers.x.bx == 0) {
        continue;
      }
      MouseInput input{button, action, shift, registers.x.dx / 8, registers.x.cx / 8};
      if (action == Action::Press) {
        const auto now = std::chrono::steady_clock::now();
        const bool is_double = now - last_click_.time < std::chrono::milliseconds(500) &&
                               last_click_.row == input.row && last_click_.column == input.column;
        input.action = is_double || registers.x.bx > 1 ? Action::DoubleClick : Action::Press;
        last_click_ = is_double ? Click{} : Click{now, input.row, input.column};
      }
      events_.emplace_back(input);
    }
  }
}

void DosConsole::idle() {
  if (alarm_on_ && bios<std::uint32_t>(kTicks) - alarm_end_ < 0x80000000u) {
    nosound();
    alarm_on_ = false;
  }
  // The thread that looks for the host address needs time.
  std::this_thread::yield();
  // Windows, OS/2 and DOSBox give the time to other programs.
  call(0x2f, 0x1680);
}

void DosConsole::alarm() {
  constexpr unsigned kTicksOfAlarm = 3;
  sound(800);
  alarm_on_ = true;
  alarm_end_ = bios<std::uint32_t>(kTicks) + kTicksOfAlarm;
}

}  // namespace openpcomm::dos
