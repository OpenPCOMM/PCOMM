// SPDX-License-Identifier: AGPL-3.0-only
// The screen of a VT terminal. The VT code of D-Modem does the commands of
// the host (third_party/dmodem-vt).
#pragma once

#include <memory>
#include <optional>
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
  /// True for a terminal that is not from DEC. The VT code has the codes of
  /// its keys.
  bool own_keys = false;
  /// True if the terminal has only one set of characters. It does not use the
  /// encoding of the session.
  bool own_characters = false;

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
    ScreenSize size = {};
    int history = 1000;      ///< The maximum number of old rows.
    std::string answerback = {};  ///< The answer to ENQ.
    /// Use the bitmap font of a PC terminal. Characters that the host loads
    /// always have a bitmap.
    bool bitmap_font = true;
    /// Permit local editing. Then the text on the screen can go to the host
    /// without a key of the user. Only the VT340 has it.
    bool local_editing = false;

    bool operator==(const Options&) const = default;
  };

  /// The longest answer to ENQ, in characters.
  static constexpr int kMaxAnswerback = 30;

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
  CellPicture picture(int position) const override;
  bool cursor_visible() const override;
  ScreenSize bitmap_size(char32_t character) const override;
  std::uint32_t bitmap_row(char32_t character, int row) const override;

  /// Show older or newer rows.
  /// @param rows  A positive number shows older rows.
  void scroll(int rows);
  /// Show the newest rows.
  void scroll_to_end() { scrolled_ = 0; }
  /// Return the number of old rows that the screen shows.
  int scrolled() const { return scrolled_; }
  /// Return the number of old rows that the terminal keeps.
  int history() const;

  /// Return true if the host wants to know the start and the end of pasted
  /// text (mode 2004 of xterm).
  bool wants_marked_paste() const;
  /// Return the modes for the keyboard.
  VtKeyboard::Modes key_modes() const;
  /// Return the bytes of a key that VtKeyboard does not have: a key with a
  /// text from the host, and the keys of a terminal that is not from DEC.
  /// @return No bytes if VtKeyboard has the key.
  Bytes key(Key key) const;
  /// Return the bytes of a character for the host.
  /// @return No value if the host cannot get the character.
  std::optional<Bytes> character(char32_t character) const;
  /// Return true if the host asked for mouse events.
  bool wants_mouse() const;
  /// Return the bytes for a mouse event, if the host asked for them.
  Bytes mouse(const MouseEvent& event) const;

  /// Return true if the keys change the screen and do not go to the host.
  bool editing() const;
  /// Return true if typed characters move the others to the right.
  bool inserting() const;
  /// Do the function of a key for local editing: the key that starts and
  /// stops it, and in edit mode the keys that change the screen. The text for
  /// the host is in take_replies().
  /// @return False if the key has no function here.
  bool edit_key(Key key);
  /// Write a typed character on the screen, in edit mode.
  void edit_character(char32_t character);

  /// Return true one time after the host sounded the bell.
  bool take_bell();
  /// Return the title from the host.
  std::string title() const;
  /// Return the text for the printer, and forget it.
  std::string take_printed();

 private:
  /// Deletes the terminal.
  struct Deleter {
    void operator()(dmc_vt* vt) const;
  };

  std::uint32_t picture_number(int row, int column) const;
  void feed(ByteView data);
  void follow_cursor();
  VtEncoding encoding() const;
  bool uses_iso_set() const;
  void follow_size();

  Options options_;
  const VtMachine& machine_;
  std::unique_ptr<dmc_vt, Deleter> vt_;
  int scrolled_ = 0;
  int machine_rows_ = 0;  ///< The rows that the VT code asks for at the start.
};

}  // namespace openpcomm
