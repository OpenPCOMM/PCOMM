// SPDX-License-Identifier: AGPL-3.0-only
// Printer sessions: the host sends print jobs. The window of the session
// shows the state of the printer.
#pragma once

#include <string>

#include "openpcomm/printer3270.h"
#include "openpcomm/screen_text.h"
#include "openpcomm/host_session.h"
#include "openpcomm/tn3270e.h"
#include "openpcomm/tn5250e.h"

namespace openpcomm {

/// The part that is the same for the printer sessions of all hosts.
class PrinterSession : public HostSession {
 public:
  void point(int) override {}
  const Screen& screen() const override { return status_; }
  OperatorInfo info() const override;
  std::optional<HostJob> take_job(Clock::time_point now) override;

 protected:
  /// @param title    The name of the session type for the window.
  /// @param options  The settings. They must live longer than the session.
  PrinterSession(std::string title, const HostPrintOptions& options);

  void on_connected() override;
  void on_disconnected() override;
  void do_key(Key) override {}
  void do_type(char32_t) override {}
  bool must_wait() const override { return false; }

  /// Return the name of the printer on the host.
  virtual std::string device_name() const = 0;
  /// Return true if a host application uses the printer.
  virtual bool in_use() const = 0;
  /// Return true if a job started and did not end.
  virtual bool in_job() const = 0;
  /// End the job also if the host did not tell its end.
  virtual void force_end() = 0;
  /// Return the next complete job.
  virtual std::optional<HostJob> next_job() = 0;
  /// Return the time without data that ends a job.
  virtual std::chrono::seconds end_time() const = 0;

  /// Learn that the host sent data of a job.
  void data_arrived() { new_data_ = true; }
  /// Show a message of the host below the state of the printer.
  void show_message(ByteView text);
  void show_message(const std::string& text);
  /// Show the state of the printer again.
  void show_status();
  bool is_connected() const { return connected_; }

 private:
  bool join(HostJob& job);

  const HostPrintOptions& options_;
  std::string title_;
  ScreenText status_;
  Bytes message_;
  bool connected_ = false;
  bool new_data_ = false;
  Clock::time_point last_data_{};
  std::optional<HostJob> waiting_;  ///< A complete job. The next job can be a part of it.
  int jobs_ = 0;
  std::size_t page_count_ = 0;
};

/// A 3270 printer session: TN3270E and a 3270 printer.
class PrinterSession3270 : public PrinterSession, private Tn3270Receiver {
 public:
  /// The settings of the session.
  struct Options {
    Printer3270::Options printer;
    /// The settings of the connection. The session sets the terminal type.
    Tn3270e::Options connection = printer_connection();
  };
  /// Return the usual settings of the connection.
  static Tn3270e::Options printer_connection();

  /// @param options  The settings.
  explicit PrinterSession3270(Options options);

  /// Return the protocol object.
  const Tn3270e& protocol() const { return telnet_; }

 private:
  Telnet& telnet() override { return telnet_; }
  void on_connected() override;
  std::string device_name() const override { return telnet_.lu_name(); }
  bool in_use() const override { return telnet_.in_3270(); }
  bool in_job() const override { return printer_.in_job(); }
  void force_end() override { printer_.end_job(true); }
  std::optional<HostJob> next_job() override { return printer_.take_job(); }
  std::chrono::seconds end_time() const override;

  CommandResult on_3270(ByteView record) override { return use(printer_.receive_3270(record)); }
  CommandResult on_scs(ByteView data) override { return use(printer_.receive_scs(data)); }
  void on_end_of_job() override { printer_.end_job(); }
  void on_sscp(ByteView text) override;
  void on_nvt(ByteView text) override { show_message(text); }
  void on_mode_changed() override { show_status(); }
  void on_bind(const BindImage& bind) override;
  void on_unbind() override { printer_.end_job(true); }
  void on_send_permission(bool) override {}
  bool on_bid() override { return true; }

  CommandResult use(CommandResult result);

  Options options_;
  Printer3270 printer_;
  Tn3270e telnet_;
};

/// A 5250 printer session: TN5250E and a 5250 printer.
class PrinterSession5250 : public PrinterSession, private Tn5250Receiver {
 public:
  /// The settings of the session.
  struct Options {
    HostPrinter::Options printer;
    /// The settings of the connection. It must have a printer device.
    Tn5250e::Options connection;
  };

  /// @param options  The settings.
  explicit PrinterSession5250(Options options);

 private:
  Telnet& telnet() override { return telnet_; }
  void on_connected() override;
  std::string device_name() const override { return telnet_.device_name(); }
  bool in_use() const override { return started_; }
  bool in_job() const override { return printer_.in_job(); }
  void force_end() override { printer_.end_job(); }
  std::optional<HostJob> next_job() override { return printer_.take_job(); }
  std::chrono::seconds end_time() const override { return std::chrono::seconds(options_.printer.print.end_seconds); }

  void on_5250(const Record5250&) override {}
  void on_text(ByteView text) override { show_message(text); }
  void on_startup(const StartupResponse& response) override;
  bool on_print(ByteView data, bool last) override;

  Options options_;
  Printer5250 printer_;
  Tn5250e telnet_;
  bool started_ = false;  ///< The host accepted the device.
};

}  // namespace openpcomm
