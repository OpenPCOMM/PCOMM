// SPDX-License-Identifier: AGPL-3.0-only
// File transfer with the program IND$FILE of a 3270 host.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openpcomm/codepage.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen3270.h"
#include "openpcomm/transfer.h"
#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// The options of IND$FILE.
struct IndFileOptions {
  enum class Host : std::uint8_t { Tso, Cms, Cics };
  enum class RecordFormat : std::uint8_t { Default, Fixed, Variable, Undefined };
  enum class Space : std::uint8_t { Default, Tracks, Cylinders, Blocks };

  Host host = Host::Tso;
  bool text = true;     ///< Change the characters between ASCII and EBCDIC.
  bool lines = true;    ///< Each line is a record of the host.
  bool append = false;  ///< Add the data to the end of the file.
  /// How the host makes a new file. 0 is the usual value of the host.
  RecordFormat format = RecordFormat::Default;
  int record_length = 0;
  int block_size = 0;
  Space space = Space::Default;
  int primary = 0, secondary = 0;
  int average_block = 0;
  std::string other = {};  ///< More options, without a change.

  bool operator==(const IndFileOptions&) const = default;

  /// Return the command that starts the transfer.
  /// @param program  The name of the program, usually IND$FILE.
  /// @param send     True to send a file to the host.
  /// @param name     The name of the host file.
  std::string command(const std::string& program, bool send, const std::string& name) const;
};

/// The screen method writes each byte with one of 77 characters, from four
/// tables. This class changes bytes to these characters, and the opposite.
class CutCode {
 public:
  /// Add one byte to the characters.
  void encode(Bytes& out, std::uint8_t byte);
  /// Change characters to bytes.
  /// @return No value if a character is not correct.
  std::optional<Bytes> decode(ByteView characters);

  /// Return the character for a number from 0 to 63.
  static std::uint8_t digit(int value);
  /// Return the number of a character, or 0 if the character has none.
  static int value(std::uint8_t digit);

 private:
  int table_ = -1;  ///< The table that the last character selected.
};

/// A transfer that uses the data stream of a 3270 display.
class ScreenTransfer : public FileTransfer {
 public:
  using FileTransfer::FileTransfer;

  /// Return the command to type on the screen.
  virtual const std::string& command() const = 0;
  /// Return true to press Clear before the command.
  virtual bool clears_screen() const = 0;
  /// Return the size of the largest field. The terminal tells it to the
  /// host, which asks for it at the start of a transfer.
  virtual int packet_size() const = 0;
  /// Do a field Data Transfer (X'D0') of the host.
  /// @param data  The data after the type of the field.
  /// @return The record for the host, or no bytes.
  virtual Bytes receive_field(ByteView data) = 0;
  /// Examine the screen after the host unlocked the keyboard.
  /// @param screen  The screen. The function writes the answer on it.
  /// @return The key for the answer. No value if the screen is not a part of
  ///         the transfer.
  virtual std::optional<Key> receive_screen(Screen3270& screen) = 0;
};

/// One transfer with IND$FILE. The host selects the method: structured
/// fields, or data on the screen.
class IndFileTransfer final : public ScreenTransfer {
 public:
  /// The settings.
  struct Options {
    bool send = true;
    std::string program = "IND$FILE";  ///< The name of the host program.
    std::string host_name;             ///< The name of the host file.
    bool clear = false;                ///< Press Clear before the command.
    IndFileOptions file;
    TransferText::Options text;
    std::chrono::seconds timeout{30};
    int packet_size = kUsualPacket;  ///< The size of the largest field.
  };
  static constexpr int kUsualPacket = 16384, kSmallestPacket = 256, kLargestPacket = 32767;

  /// @param options  The settings.
  /// @param file     The file on this computer.
  IndFileTransfer(const Options& options, std::unique_ptr<TransferFile> file);

  const Options& options() const { return options_; }
  const std::string& command() const override { return command_; }
  bool clears_screen() const override { return options_.clear; }
  int packet_size() const override { return options_.packet_size; }
  Bytes receive_field(ByteView data) override;
  std::optional<Key> receive_screen(Screen3270& screen) override;
  /// Answer a field that no transfer waits for. The host program then ends.
  static Bytes refuse_field(ByteView data);

 private:
  std::optional<Bytes> next_data(std::size_t size);
  bool store(ByteView data);
  void finish(const std::string& host_text);

  Bytes open_field(ByteView data);
  Bytes insert_field(ByteView data);
  Bytes get_field();

  std::string message_on(const Screen3270& screen) const;
  Key control_screen(Screen3270& screen);
  Key request_screen(Screen3270& screen);
  Key data_screen(Screen3270& screen);
  Key stop_screen(Screen3270& screen, int reason, const std::string& cause);

  Options options_;
  std::string command_;
  TransferText text_;
  CutCode code_;
  Bytes waiting_;             ///< Data of the file that the host did not get yet.
  std::size_t used_ = 0;      ///< The part of waiting_ that the host has.
  bool end_ = false;          ///< True at the end of the file.
  bool message_open_ = false;  ///< True if the host sends a message and not the file.
  std::uint32_t record_ = 1;
  std::string cause_;  ///< Why this side stopped the transfer.
};

}  // namespace openpcomm
