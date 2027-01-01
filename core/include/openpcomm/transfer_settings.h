// SPDX-License-Identifier: AGPL-3.0-only
// The settings for file transfers, and lists of files.
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/ind_file.h"
#include "openpcomm/ini_file.h"
#include "openpcomm/stream_transfer.h"

namespace openpcomm {

/// The options for one type of file, with a name that the user selects.
struct TransferType {
  std::string name;
  IndFileOptions options = {};  ///< The host in it has no function.

  bool operator==(const TransferType&) const = default;

  /// Return the types of a new session: Text, Binary and Append.
  static std::vector<TransferType> usual();
  /// Read a type from a line of a profile.
  static std::optional<TransferType> parse(const std::string& line);
  /// Return the line for a profile.
  std::string line() const;
};

/// One file to send or to receive.
struct TransferItem {
  std::string local;  ///< The path on this computer.
  std::string host;   ///< The name of the host file.
  std::string type;   ///< The name of a transfer type.

  bool operator==(const TransferItem&) const = default;

  /// Read an item from a line of a file.
  static std::optional<TransferItem> parse(const std::string& line);
  /// Return the line for a file.
  std::string line() const;
};

/// A rule that makes the name of the second file and selects the type.
/// `local` and `host` are patterns, in which * is for any characters.
using TransferTemplate = TransferItem;

/// The settings for the transfers of a VT session.
struct ModemSettings {
  ModemProtocol protocol = ModemProtocol::Zmodem;
  bool start_host = false;  ///< Type the command that starts the program of the host.
  bool resume = false;      ///< Continue a file of which the other side has a part.
  bool ask = true;          ///< Ask the user when the host starts a ZMODEM transfer.

  bool operator==(const ModemSettings&) const = default;
};

/// The settings of one session.
struct TransferSettings {
  /// When to press Clear before the command.
  enum class Clear : std::uint8_t {
    Usual,  ///< Not for TSO.
    Always,
    Never,
  };
  static constexpr std::size_t kMaxTypes = 32, kMaxTemplates = 32;

  IndFileOptions::Host host = IndFileOptions::Host::Tso;
  std::string program = "IND$FILE";
  /// A partitioned data set of TSO, or the letter of a CMS disk, for a new
  /// name of a host file.
  std::string place;
  std::string folder;  ///< The folder on this computer, or an empty text for the folder of the profile.
  int packet_size = IndFileTransfer::kUsualPacket;
  int timeout = 30;       ///< In seconds. 0 is no limit.
  int pause = 1000;       ///< The time between two files, in milliseconds.
  Clear clear = Clear::Usual;
  int local_page = PcCodePage::kUtf8;
  TranslationChanges changes;  ///< The changes to the translation table.
  std::vector<TransferType> types = TransferType::usual();
  std::vector<TransferTemplate> templates;
  ModemSettings modem;

  bool operator==(const TransferSettings&) const = default;

  /// Read the settings from a profile.
  static TransferSettings read(const IniFile& file);
  /// Write the settings that are different from the ones in the file.
  void write(IniFile& file) const;

  /// Return the type with a name, or nullptr.
  const TransferType* find_type(const std::string& name) const;
  /// Make the name of the second file and the type from the name of the
  /// first one. The first template that fits has priority.
  /// @param send  True if `name` is a file of this computer.
  /// @param name  The name or the path of the file.
  /// @return All three parts.
  TransferItem complete(bool send, const std::string& name) const;
  /// Return the options of the transfer for a file.
  /// @param send       True to send.
  /// @param item       The file.
  /// @param host_page  The code page of the host.
  /// @return No value if the type is not known.
  std::optional<IndFileTransfer::Options> options(bool send, const TransferItem& item, int host_page) const;
};

/// A list of files, which a user can save.
struct TransferList {
  std::vector<TransferItem> items;

  /// Read a list file.
  static TransferList read(const IniFile& file);
  /// Return the file for the list.
  IniFile to_file() const;
};

/// Return the changes of a translation table as text, for example
/// "20AC:9F 00A3:4A".
std::string to_text(const TranslationChanges& changes);
/// Read the changes of a translation table.
/// @return No value if the text has an error.
std::optional<TranslationChanges> parse_changes(const std::string& text);

}  // namespace openpcomm
