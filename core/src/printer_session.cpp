// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_session.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr int kRows = 12, kColumns = 64;
constexpr std::size_t kMaxMessage = 2000;

/// Return the bytes of a text.
ByteView view_of(const std::string& text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

/// Return a text from EBCDIC data, for the characters of ASCII.
Bytes to_ascii(ByteView text, const CodePage& page) {
  Bytes out;
  for (const std::uint8_t byte : text) {
    const char32_t character = page.to_unicode(byte);
    if (byte == 0x15) {
      append(out, view_of("\r\n"));
    } else if (character >= 0x20 && character < 0x100) {
      out.push_back(static_cast<std::uint8_t>(character));
    }
  }
  return out;
}

}  // namespace

PrinterSession::PrinterSession(std::string title, const HostPrintOptions& options)
    : options_(options), title_(std::move(title)), status_(kRows, kColumns) {}

void PrinterSession::on_connected() {
  connected_ = true;
  new_data_ = false;
  message_.clear();
  show_status();
}

void PrinterSession::on_disconnected() {
  // The session is the end of each job that did not end.
  force_end();
  connected_ = false;
  show_status();
}

OperatorInfo PrinterSession::info() const {
  OperatorInfo out;
  if (connected_) {
    out.inhibit = Inhibit::None;
    out.owner = in_use() ? OperatorInfo::Owner::Application : OperatorInfo::Owner::None;
    out.lu_name = device_name();
  }
  return out;
}

void PrinterSession::show_message(ByteView text) {
  append(message_, text);
  if (message_.size() > kMaxMessage) {
    message_.erase(message_.begin(), message_.end() - kMaxMessage);
  }
  show_status();
}

void PrinterSession::show_message(const std::string& text) { show_message(view_of(text)); }

void PrinterSession::show_status() {
  const std::string name = device_name();
  const char* const state = !connected_ ? "There is no connection"
                            : in_job()  ? "The host sends a print job"
                            : in_use()  ? "Ready. The host uses the printer"
                                        : "The host does not use the printer";
  const std::string text = title_ + "\r\n\r\nDevice        " + (name.empty() ? "No name from the host" : name) +
                           "\r\nState         " + state + "\r\nPrint jobs    " + std::to_string(jobs_) +
                           "\r\nPages         " + std::to_string(page_count_) + "\r\n\r\n";
  status_.clear();
  status_.write(view_of(text));
  status_.write(message_);
}

/// Add a job to the end of the one that waits.
/// @return False if the two jobs cannot be one job.
bool PrinterSession::join(HostJob& job) {
  if (waiting_ && waiting_->raw.empty() != job.raw.empty()) {
    return false;
  }
  if (!waiting_) {
    waiting_ = std::move(job);
  } else {
    std::ranges::move(job.pages, std::back_inserter(waiting_->pages));
    append(waiting_->raw, job.raw);
  }
  return true;
}

std::optional<HostJob> PrinterSession::take_job(Clock::time_point now) {
  const bool changed = std::exchange(new_data_, false);
  if (changed) {
    last_data_ = now;
  }
  const auto quiet = now - last_data_;
  if (const auto limit = end_time(); limit.count() > 0 && in_job() && quiet >= limit) {
    force_end();
  }
  std::optional<HostJob> out;
  while (!out) {
    std::optional<HostJob> job = next_job();
    if (!job) {
      const bool complete = options_.join_seconds == 0 || !connected_ ||
                            (!in_job() && quiet >= std::chrono::seconds(options_.join_seconds));
      if (complete) {
        out = std::exchange(waiting_, std::nullopt);
      }
      break;
    }
    if (options_.join_seconds == 0) {
      out = std::move(job);
    } else if (!join(*job)) {
      out = std::exchange(waiting_, std::move(job));
    }
  }
  if (out) {
    ++jobs_;
    page_count_ += out->pages.size();
  }
  if (out || changed) {
    show_status();
  }
  return out;
}

// ---------------------------------------------------------------------------
// The 3270 printer

Tn3270e::Options PrinterSession3270::printer_connection() {
  Tn3270e::Options out;
  out.terminal_type = "IBM-3287-1";
  out.functions = Tn3270e::printer_functions();
  out.printer = true;
  return out;
}

PrinterSession3270::PrinterSession3270(Options options)
    : PrinterSession("3270 printer session", options_.printer.print),
      options_(std::move(options)),
      printer_(options_.printer),
      telnet_(options_.connection, *this) {
  show_status();
}

void PrinterSession3270::on_connected() {
  telnet_.reset();
  printer_.reset();
  PrinterSession::on_connected();
}

std::chrono::seconds PrinterSession3270::end_time() const {
  // Without this limit, a job of a host that tells no end would wait until
  // the connection closes.
  constexpr std::chrono::seconds kUsual{10};
  const int seconds = options_.printer.print.end_seconds;
  return seconds > 0 || telnet_.host_ends_jobs() ? std::chrono::seconds(seconds) : kUsual;
}

void PrinterSession3270::on_sscp(ByteView text) { show_message(ByteView(to_ascii(text, *options_.printer.codepage))); }

void PrinterSession3270::on_bind(const BindImage& bind) {
  const ScreenSize usual = options_.printer.alternate;
  printer_.set_sizes({bind.default_rows, bind.default_columns},
                     bind.has_sizes && bind.has_alternate ? ScreenSize{bind.alternate_rows, bind.alternate_columns} : usual);
  show_status();
}

/// Send the replies after a command.
/// @param result  The result of the command.
CommandResult PrinterSession3270::use(CommandResult result) {
  data_arrived();
  while (const auto reply = printer_.take_reply()) {
    if (reply->scs) {
      telnet_.send_scs(reply->data);
    } else {
      telnet_.send(reply->data);
    }
  }
  return result;
}

// ---------------------------------------------------------------------------
// The 5250 printer

PrinterSession5250::PrinterSession5250(Options options)
    : PrinterSession("5250 printer session", options_.printer.print),
      options_(std::move(options)),
      printer_(options_.printer),
      telnet_(options_.connection, *this) {
  show_status();
}

void PrinterSession5250::on_connected() {
  telnet_.reset();
  printer_.reset();
  started_ = false;
  PrinterSession::on_connected();
}

void PrinterSession5250::on_startup(const StartupResponse& response) {
  started_ = response.success();
  if (started_) {
    show_status();
  } else {
    show_message(response.message() + "\r\n");
  }
}

bool PrinterSession5250::on_print(ByteView data, bool last) {
  data_arrived();
  printer_.receive(data);
  if (last) {
    printer_.end_job();
  }
  return true;
}

}  // namespace openpcomm
