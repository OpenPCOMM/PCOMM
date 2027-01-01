// SPDX-License-Identifier: AGPL-3.0-only
// The common part of the printers that a host sends jobs to.
#pragma once

#include <deque>
#include <optional>

#include "openpcomm/codepage.h"
#include "openpcomm/host_pages.h"
#include "openpcomm/scs.h"

namespace openpcomm {

/// The paper of a printer and its complete jobs. A derived class uses the
/// data of one type of host.
class HostPrinter {
 public:
  /// The settings of the printer.
  struct Options {
    HostPrintOptions print;
    /// The host code page. It must live longer than the printer.
    const CodePage* codepage = CodePage::find(37);
  };

  /// Return true if a job started and did not end.
  bool in_job() const { return pages_.has_output(); }
  /// Return the next complete job.
  std::optional<HostJob> take_job();

 protected:
  explicit HostPrinter(const Options& options) : options_(options), pages_(options_.print) {}
  HostPrinter(const HostPrinter&) = delete;
  HostPrinter& operator=(const HostPrinter&) = delete;
  ~HostPrinter() = default;

  /// Put the pages in the list of complete jobs. An empty job has no
  /// function. The next job starts with the initial form.
  void store_job();
  /// Remove all pages and jobs.
  void clear();

  Options options_;
  HostPages pages_;

 private:
  std::deque<HostJob> jobs_;
};

/// A 5250 printer without a connection.
class Printer5250 : public HostPrinter {
 public:
  /// @param options  The settings.
  explicit Printer5250(const Options& options);

  /// Go back to the state after power-on. The jobs are lost.
  void reset();
  /// Use a part of a job.
  void receive(ByteView data) { scs_.receive(data); }
  /// Complete the job.
  void end_job();

 private:
  Scs5250Reader scs_;
};

}  // namespace openpcomm
