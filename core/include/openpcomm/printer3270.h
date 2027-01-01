// SPDX-License-Identifier: AGPL-3.0-only
// A 3270 printer: it makes print jobs from the data of a host. The data is an
// SNA character string (LU type 1) or a 3270 data stream (LU type 3).
#pragma once

#include <deque>
#include <optional>

#include "openpcomm/host_pages.h"
#include "openpcomm/scs.h"
#include "openpcomm/screen3270.h"
#include "openpcomm/structured_fields.h"

namespace openpcomm {

/// A 3270 printer without a connection.
class Printer3270 : private StructuredFields {
 public:
  /// The settings of the printer.
  struct Options {
    HostPrintOptions print;
    /// The host code page. It must live longer than the printer.
    const CodePage* codepage = CodePage::find(37);
    /// The size of the buffer after Erase/Write Alternate.
    ScreenSize alternate = {43, 80};
  };
  /// Data for the host.
  struct Reply {
    bool scs = false;  ///< True for a reply on an LU 1 session.
    Bytes data;
  };

  /// @param options  The settings.
  explicit Printer3270(const Options& options);

  /// Go back to the state after power-on. The jobs are lost.
  void reset();
  /// Set the sizes of the buffer that a BIND gives.
  void set_sizes(ScreenSize normal, ScreenSize alternate);

  /// Do a record with a 3270 command (LU 3).
  CommandResult receive_3270(ByteView record);
  /// Do a record with SCS data (LU 1). The host can put structured fields in
  /// the record after a header.
  CommandResult receive_scs(ByteView record);
  /// End the job. This has no function between the Begin of File and the End
  /// of File fields of a host.
  /// @param force  True to end the job also there.
  void end_job(bool force = false);

  /// Return true if a job started and did not end.
  bool in_job() const { return pages_.has_output() || unprinted_; }
  /// Return the next complete job.
  std::optional<HostJob> take_job();
  /// Return the next reply for the host.
  std::optional<Reply> take_reply();

 private:
  CommandResult write(std::uint8_t command, ByteView data);
  void print_buffer();
  void print_lines(std::span<const DisplayCell> cells, int length);
  void print_stream(std::span<const DisplayCell> cells);
  void finish_job();

  CommandResult structured_field(std::uint8_t id, ByteView data) override;
  Bytes query_codes() const override;
  void append_query_reply(Bytes& out, std::uint8_t code) const override;
  void send_query_reply(Bytes fields) override;

  Options options_;
  HostPages pages_;
  ScsReader scs_;
  ScreenSize normal_, alternate_;
  Screen3270 buffer_;
  int line_length_ = 0;     ///< The print format of the last command. 0 is a stream with its own new lines.
  bool unprinted_ = false;  ///< The buffer has data that did not print.
  bool lu1_ = false;        ///< The record has SCS data.
  bool in_file_ = false;    ///< A Begin of File came, but no End of File.
  std::deque<HostJob> jobs_;
  std::deque<Reply> replies_;
};

}  // namespace openpcomm
