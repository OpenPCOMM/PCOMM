// SPDX-License-Identifier: AGPL-3.0-only
// The SNA character string (SCS): the print data of 3270 and 5250 hosts.
#pragma once

#include <cstdint>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"
#include "openpcomm/host_pages.h"

namespace openpcomm {

/// Does the control codes of an SCS data stream and prints its characters.
/// The codes are the ones of the architecture. A derived class adds the
/// codes that only one type of host has.
class ScsReader {
 public:
  /// @param pages     The paper. It must live longer than this object.
  /// @param codepage  The host code page. It must live longer than this object.
  /// @param options   The settings. They must live longer than this object.
  ScsReader(HostPages& pages, const CodePage& codepage, const HostPrintOptions& options)
      : pages_(pages), codepage_(&codepage), options_(options) {}
  virtual ~ScsReader() = default;

  /// Use data from the host. A control code can start in one call and end in
  /// the next one.
  void receive(ByteView data);
  /// Go back to the state before the first data.
  virtual void reset();

 protected:
  /// Return the length of a control code with its parameters.
  /// @param data  The data, from the code.
  /// @return 0 if more data is necessary to know the length.
  virtual std::size_t length_of(ByteView data) const;
  /// Do a control code that has no parameters, or a fixed number of them.
  /// @param code  The code and its parameters.
  virtual void control(ByteView code);
  /// Do a control code of the group X'2B'.
  /// @param group  The byte after X'2B'.
  /// @param data   The parameters after the length byte.
  virtual void format(std::uint8_t group, ByteView data);
  /// Do a code of the group X'2BD2'.
  /// @param type  The type of the code.
  /// @param data  The parameters after the type.
  virtual void page_format(std::uint8_t type, ByteView data);

  /// Put a character on the paper.
  /// @param character  The character.
  /// @param wide       True if the character uses two columns.
  virtual void put(char32_t character, bool wide) { pages_.put(character, wide); }

  /// Print a character, or the substitute if it is not in the code page.
  void print(std::uint8_t byte, bool apl = false);
  /// Print a two-byte character, or a wide space if it has no character.
  void print_double(int code);

  HostPages& pages_;
  const CodePage* codepage_;
  const HostPrintOptions& options_;
  char32_t substitute_ = U'-';  ///< The character for a code without one.

 private:
  void set_attribute(std::uint8_t type, std::uint8_t value);
  void move(std::uint8_t function, int value);
  void transparent(ByteView data);

  Bytes rest_;  ///< The start of a control code that is not complete.
  bool apl_ = false;
  bool shifted_ = false;  ///< True between Shift Out and Shift In.
  bool pairs_ = false;    ///< True if an attribute selects two-byte characters.
};

/// Adds the codes of 5250 hosts: fonts, emphasis, margins in 1/1440 inch, and
/// data for the printer from Host Print Transform.
class Scs5250Reader : public ScsReader {
 public:
  Scs5250Reader(HostPages& pages, const CodePage& codepage, const HostPrintOptions& options)
      : ScsReader(pages, codepage, options), initial_page_(&codepage) {}
  void reset() override;

 protected:
  std::size_t length_of(ByteView data) const override;
  void control(ByteView code) override;
  void format(std::uint8_t group, ByteView data) override;
  void page_format(std::uint8_t type, ByteView data) override;
  void put(char32_t character, bool wide) override;

 private:
  void font(std::uint8_t type, ByteView values);

  const CodePage* initial_page_;
  char32_t overstrike_ = 0;  ///< This character prints on each character, if it is not 0.
};

/// Return the color on paper for a 3270 color code, as 0xRRGGBB.
/// @param code  A code from X'F1' to X'FF'. Each other code gives black.
std::uint32_t print_color(std::uint8_t code);

}  // namespace openpcomm
