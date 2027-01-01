// SPDX-License-Identifier: AGPL-3.0-only
// A 3270 display terminal: commands, structured fields, partitions and keys.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "openpcomm/auxiliary_devices.h"
#include "openpcomm/ind_file.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen3270.h"
#include "openpcomm/structured_fields.h"

namespace openpcomm {

/// Return the size of a 3270 model.
/// @param model  A number from 2 to 5. A different number gives model 2.
ScreenSize model_size(int model);

/// A 3270 display terminal. Records from the host go in. Records for the
/// host come out of take_output().
///
/// Usually, the terminal has one screen. A host program can divide the
/// display into partitions. Each partition has its own screen and a window
/// on the display, and one of them has the cursor.
class Terminal3270 : public Screen, private StructuredFields {
 public:
  /// The settings of the terminal.
  struct Options {
    /// The alternate size. The product cannot be more than 16,383.
    ScreenSize alternate = {24, 80};
    /// The host code page. It must live longer than the terminal.
    const CodePage* codepage = CodePage::find(37);
    /// False for a terminal without color and highlighting.
    bool extended = true;
    /// True to accept only numbers in a numeric field.
    bool numeric_lock = true;
    /// True to tell the host that the terminal has partitions. The terminal
    /// does the partition commands also when this is false.
    bool offer_partitions = false;
    /// False for a terminal without symbols and graphics from the host.
    bool graphics = true;
  };

  /// @param options  The settings.
  explicit Terminal3270(Options options);

  /// Go back to the state after power-on.
  void reset();
  /// Set the sizes that a BIND gives.
  /// @param normal     The default size.
  /// @param alternate  The alternate size. It cannot be larger than the
  ///                   size in the options.
  void set_sizes(ScreenSize normal, ScreenSize alternate);

  /// Do a command from the host.
  /// @param record  The command code and its data.
  CommandResult receive(ByteView record);
  /// Show text from the SNA control point.
  void receive_text(ByteView text);

  /// Do the function of a key.
  /// @param key  The key. Attention and SysReq have no function here.
  void key(Key key);
  /// Type a character.
  void type(char32_t character);
  /// Move the cursor to a position on the display, as a mouse click does.
  void point(int position);
  /// Return true if the host divided the display into partitions.
  bool has_partitions() const { return explicit_; }

  /// Give the data for file transfers to an object.
  /// @param transfer  The transfer, or nullptr. The terminal does not own it.
  void set_transfer(ScreenTransfer* transfer);

  /// Return the programs that exchange structured fields with the host.
  AuxiliaryDevices& devices() { return devices_; }
  /// Send the structured fields of a device to the host.
  /// @param id  The ID of the device.
  void send_fields(int id, ByteView fields);

  /// Return the next record for the host.
  /// @return No value if there is none.
  std::optional<Bytes> take_output();
  /// Return true one time after the host sounds the alarm.
  bool take_alarm() { return std::exchange(alarm_, false); }
  /// Return true one time after the host asks for a print of the screen.
  bool take_print_request() { return std::exchange(print_, false); }

  /// Return the cause of a locked keyboard.
  Inhibit inhibit() const { return inhibit_; }
  /// Lock or unlock the keyboard.
  void set_inhibit(Inhibit inhibit) { inhibit_ = inhibit; }
  /// Return true if the keyboard inserts characters.
  bool insert_mode() const { return insert_mode_; }
  /// Send the typed text as control point text. True after on_sscp().
  void set_text_mode(bool text) { text_mode_ = text; }

  /// Return the screen of the partition that has the cursor.
  const Screen3270& active_screen() const { return *active().screen; }
  Screen3270& active_screen() { return *active().screen; }

  void render(std::span<DisplayCell> cells) const override;
  CellPicture picture(int position) const override;

 private:
  /// A screen and its window on the display.
  struct Partition {
    std::unique_ptr<Screen3270> screen;
    int view_row = 0, view_column = 0;      ///< The place of the window on the display.
    int view_rows = 0, view_columns = 0;    ///< The size of the window.
    int first_row = 0, first_column = 0;    ///< The first cell of the screen in the window.
  };

  CommandResult write(Partition& partition, std::uint8_t command, ByteView data);
  CommandResult read(const Partition& partition, int pid, std::uint8_t command, std::uint8_t aid);
  void erase(Partition& partition, bool alternate);
  CommandResult structured_field(std::uint8_t id, ByteView data) override;
  CommandResult read_partition(ByteView data);
  CommandResult create_partition(ByteView data);
  CommandResult outbound_3270(ByteView data);
  CommandResult set_reply_mode(ByteView data);
  CommandResult graphics_field(ByteView data);
  CharacterSets character_sets() const;
  void append_symbol_stores(Bytes& out) const;
  Bytes query_codes() const override;
  void append_query_reply(Bytes& out, std::uint8_t code) const override;
  void send_query_reply(Bytes fields) override;
  std::vector<ByteView> other_replies() const override { return devices_.replies(); }

  Partition& active() { return partitions_.at(active_id_); }
  const Partition& active() const { return partitions_.at(active_id_); }
  Partition* find_partition(int pid);
  std::unique_ptr<Screen3270> make_screen(ScreenSize size) const;
  void use_one_partition();
  void activate(int pid);
  void send_inbound(int pid, const Bytes& data);
  void receive_transfer(ByteView data);
  void send_structured(Bytes record);
  void send_aid(std::uint8_t aid);
  void clear_key();
  void use_edit_result(EditResult result);
  void update_cursor();

  Options options_;
  /// On the heap, because the screens point to it.
  std::unique_ptr<SymbolSets> symbols_ = std::make_unique<SymbolSets>();
  ScreenSize normal_;
  ScreenSize alternate_;
  std::map<int, Partition> partitions_;
  int active_id_ = 0;
  bool explicit_ = false;  ///< True after Create Partition.
  std::uint8_t aid_;
  Inhibit inhibit_ = Inhibit::NotConnected;
  bool insert_mode_ = false;
  bool alarm_ = false;
  bool print_ = false;
  bool text_mode_ = false;
  int text_start_ = 0;
  std::vector<Bytes> output_;
  ScreenTransfer* transfer_ = nullptr;
  int transfer_size_ = IndFileTransfer::kUsualPacket;  ///< The size that the host gets.
  Bytes transfer_reply_;  ///< The last record of a file transfer, or of a device.
  AuxiliaryDevices devices_;
};

}  // namespace openpcomm
