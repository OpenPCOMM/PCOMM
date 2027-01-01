// SPDX-License-Identifier: AGPL-3.0-only
// Changes the text of a file between this computer and a transfer program of
// a 3270 host.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"

namespace openpcomm {

/// A code page for text files on this computer: UTF-8, or one byte for each
/// character.
class PcCodePage {
 public:
  static constexpr int kUtf8 = 65001;

  /// Find a code page.
  /// @return A null pointer if the program does not have it.
  static const PcCodePage* find(int number);
  /// Return the numbers of all code pages. UTF-8 is the first one.
  static std::vector<int> numbers();

  int number() const { return number_; }
  /// Change a byte to Unicode. Do not use it for UTF-8.
  /// @return The character, or 0.
  char32_t to_unicode(std::uint8_t byte) const { return byte < 0x80 ? byte : unicode_[byte - 0x80]; }
  /// Add a character to text. A character that is not in the code page
  /// becomes a question mark.
  void append(Bytes& out, char32_t character) const;

 private:
  /// @param unicode  The characters after ASCII, or a null pointer for UTF-8.
  PcCodePage(int number, const std::uint16_t* unicode);
  static const std::vector<PcCodePage>& all();

  int number_;
  const std::uint16_t* unicode_;
  std::map<char32_t, std::uint8_t> bytes_;
};

/// Changes to the translation: characters with the host codes that they get.
/// The same change also operates in the opposite direction.
using TranslationChanges = std::vector<std::pair<char32_t, std::uint8_t>>;

/// Changes the text of one file. The transfer program IND$FILE changes ASCII
/// to EBCDIC with a fixed table, and it does not know the code page of the
/// user. This class makes the ASCII for which the host gets the correct
/// EBCDIC, and the opposite. Each byte of a two-byte character also goes
/// through that table. The parts of a file can have any size.
class TransferText {
 public:
  /// The settings.
  struct Options {
    const CodePage* host = CodePage::find(37);
    const PcCodePage* local = PcCodePage::find(PcCodePage::kUtf8);
    /// True if the ends of lines are CR LF for the host. Then the program
    /// also accepts LF, and it removes the end sign X'1A' of a file.
    bool lines = true;
    /// True if the lines of the local file end with LF only, as on Linux and
    /// macOS. It has a function only for text from the host, with `lines`.
    bool local_line_feed = false;
    TranslationChanges changes = {};
  };
  explicit TransferText(const Options& options);

  /// Change text for the host.
  /// @param text  The next part of the file.
  /// @param last  True if no more parts come.
  Bytes to_host(ByteView text, bool last);
  /// Change text from the host.
  /// @param data  The next part.
  Bytes to_local(ByteView data);

 private:
  std::uint8_t host_byte(char32_t character) const;
  void add(Bytes& out, char32_t character);
  void shift(Bytes& out, bool wide);
  bool take_pair(Bytes& out, std::uint8_t byte);

  Options options_;
  std::array<std::uint8_t, 256> to_host_{};  ///< For the first 256 characters of Unicode.
  std::array<Bytes, 256> to_local_;
  std::string rest_;  ///< The start of a character that is not complete.
  char32_t last_ = 0;
  bool carriage_return_ = false;  ///< A CR from the host that can be the start of CR LF.
  bool first_ = true;
  bool wide_to_host_ = false;  ///< The host data is after a Shift Out.
  bool wide_to_local_ = false;
  std::optional<std::uint8_t> half_;  ///< The first byte of a pair from the host.
};

}  // namespace openpcomm
