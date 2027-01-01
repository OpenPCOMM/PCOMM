// SPDX-License-Identifier: AGPL-3.0-only
// The structured fields of a 3270 host, for displays and printers.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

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

  /// Add the end of a query reply for the character sets: the host code page
  /// and the APL set. Each set has 7 bytes, and more sets can follow.
  /// @param out         The reply. It has the size of a character already.
  /// @param charset_id  The IDs of the host code page.
  /// @param formats     The types of symbols that the host can load.
  static void append_character_sets(Bytes& out, std::uint32_t charset_id, std::uint32_t formats = 0);
};

}  // namespace openpcomm
