// SPDX-License-Identifier: AGPL-3.0-only
// The screen of a VT terminal. The VT code of D-Modem does the commands of
// the host (third_party/dmodem-vt).
#pragma once

#include <memory>
#include <span>
#include <string>

#include "openpcomm/bytes.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"
#include "openpcomm/vt_keyboard.h"

struct dmc_vt;

namespace openpcomm {

/// A terminal that the program can act as.
struct VtMachine {
  const char* name;       ///< The name in a profile, for example VT220.
  const char* engine_id;  ///< The name in the VT code.
  VtKeyboard::Level level;

  /// Return all machines.
  static std::span<const VtMachine> all();
  /// Find a machine from its name.
  /// @return The VT220 if there is no machine with this name.
  static const VtMachine& find(const std::string& name);
};

/// The screen, the old rows and the state of a VT terminal.
class ScreenVt : public Screen {
 public:
  /// The settings of the terminal.
  struct Options {
    std::string machine = "VT220";  ///< A name from VtMachine.
    VtEncoding encoding = VtEncoding::Utf8;
    ScreenSize size;
    int history = 1000;      ///< The maximum number of old rows.
    std::string answerback;  ///< The answer to ENQ.
  };

  /// @param options  The settings.
  explicit ScreenVt(Options options);
  ~ScreenVt() override;

  /// Go back to the state after power on. The old rows go away.
  void reset();
  /// Use bytes from the host.
  void write(ByteView data);
  /// Return the answers for the host.
  Bytes take_replies();

  void render(std::span<DisplayCell> cells) const override;
  bool cursor_visible() const override;

  /// Show older or newer rows.
  /// @param rows  A positive number shows older rows.
  void scroll(int rows);
  /// Show the newest rows.
  void scroll_to_end() { scrolled_ = 0; }
  /// Return the number of old rows that the screen shows.
  int scrolled() const { return scrolled_; }
  /// Return the number of old rows that the terminal keeps.
  int history() const;

  /// Return the modes for the keyboard.
  VtKeyboard::Modes key_modes() const;
  /// Return the bytes of a function key with Shift. It is the text of the
  /// host, or the code of xterm if the host loaded no text.
  /// @param number  The number of the key, 6 to 20.
  Bytes user_key(int number) const;
  /// Return the bytes for a mouse event, if the host asked for them.
  Bytes mouse(const MouseEvent& event) const;

  /// Return true one time after the host sounded the bell.
  bool take_bell();
  /// Return the title from the host.
  std::string title() const;
  /// Return the text for the printer, and forget it.
  std::string take_printed();

  /// Return the size of the bitmap of a character.
  /// @return Rows and columns in pixels. The size is 0 if the terminal has no
  ///         bitmap for the character.
  ScreenSize bitmap_size(char32_t character) const;
  /// Return one row of a bitmap. The pixel at the left is the highest bit.
  std::uint32_t bitmap_row(char32_t character, int row) const;

 private:
  /// Deletes the terminal.
  struct Deleter {
    void operator()(dmc_vt* vt) const;
  };

  void feed(ByteView data);
  void follow_size();

  Options options_;
  const VtMachine& machine_;
  std::unique_ptr<dmc_vt, Deleter> vt_;
  int scrolled_ = 0;
};

}  // namespace openpcomm
