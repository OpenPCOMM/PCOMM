// SPDX-License-Identifier: AGPL-3.0-only
// The structured fields of a 3270 host, for displays and printers.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

class CodePage;

/// Divides a Write Structured Field command into its fields, and answers the
/// queries of the host about the device.
class StructuredFields {
 protected:
  ~StructuredFields() = default;

  /// Do all structured fields of one command.
  /// @param data  The fields. Each has a length, an ID and data.
  CommandResult structured_fields(ByteView data);
  /// Answer a query of the host.
  /// @param data  The data of a Read Partition field.
  /// @return No value if the field is not a query.
  std::optional<CommandResult> answer_query(ByteView data);

  /// Do one structured field.
  /// @param id    The type of the field.
  /// @param data  The data after the type.
  virtual CommandResult structured_field(std::uint8_t id, ByteView data) = 0;
  /// Return the types of query replies that the device has.
  virtual Bytes query_codes() const = 0;
  /// Add the data of one query reply.
  /// @param out   The reply, which has the type already.
  /// @param code  The type. It is not the summary.
  virtual void append_query_reply(Bytes& out, std::uint8_t code) const = 0;
  /// Return the query replies of other devices, as structured fields with
  /// their lengths.
  virtual std::vector<ByteView> other_replies() const { return {}; }
  /// Send query replies to the host.
  /// @param fields  The replies as structured fields.
  virtual void send_query_reply(Bytes fields) = 0;

  /// One character set in a query reply.
  struct CharacterSet {
    std::uint8_t number = 0;
    std::uint8_t flags = 0;
    std::uint8_t id = 0;        ///< The ID in the attributes of the host.
    std::uint32_t charset = 0;  ///< The character set ID and the code page ID.
  };
  /// The data of the query reply for the character sets.
  struct CharacterSets {
    std::uint8_t flags = 0x82;   ///< APL characters are possible, and the sets have IDs.
    std::uint8_t symbols = 0;    ///< The flags for the symbols that the host loads.
    std::uint8_t width = 0;      ///< The width of a character in pixels.
    std::uint8_t height = 0;     ///< The height of a character in pixels.
    std::uint32_t formats = 0;   ///< The types of symbols that the host can load.
    std::vector<CharacterSet> more;  ///< The sets after the ones of the code page.
  };
  /// Add the query reply for the character sets: the host code page, the APL
  /// set, and the two-byte characters of the code page.
  static void append_character_sets(Bytes& out, const CodePage& codepage, const CharacterSets& sets);
};

}  // namespace openpcomm
