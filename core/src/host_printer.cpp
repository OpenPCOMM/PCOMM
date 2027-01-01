// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/host_printer.h"

#include <utility>

namespace openpcomm {

std::optional<HostJob> HostPrinter::take_job() {
  if (jobs_.empty()) {
    return std::nullopt;
  }
  HostJob out = std::move(jobs_.front());
  jobs_.pop_front();
  return out;
}

void HostPrinter::store_job() {
  if (HostJob job = pages_.take(); !job.pages.empty() || !job.raw.empty()) {
    jobs_.push_back(std::move(job));
  }
  pages_.reset();
}

void HostPrinter::clear() {
  pages_.reset();
  jobs_.clear();
}

Printer5250::Printer5250(const Options& options)
    : HostPrinter(options), scs_(pages_, *options_.codepage, options_.print) {}

void Printer5250::reset() {
  clear();
  scs_.reset();
}

void Printer5250::end_job() {
  store_job();
  scs_.reset();
}

}  // namespace openpcomm
