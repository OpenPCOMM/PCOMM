// SPDX-License-Identifier: AGPL-3.0-only
// XMODEM, YMODEM, ZMODEM and Kermit for a VT session.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/stream_transfer.h"

struct dmc_xfer;

namespace openpcomm {

/// A transfer with one of the protocols of D-Modem. The protocol operates in
/// its own thread. This class moves the data between the thread and the
/// session, thus only its own functions need the lock of the thread.
class ModemTransfer final : public StreamTransfer {
 public:
  /// The settings.
  struct Options {
    ModemProtocol protocol = ModemProtocol::Zmodem;
    bool send = true;
    std::vector<std::string> files;  ///< The paths of the files to send.
    std::string folder;              ///< The folder for the files that the host sends.
    /// The name of the file that the host sends with XMODEM, which does not
    /// send a name.
    std::string name;
    std::string command;  ///< The text to type on the host, or an empty text.
    /// Continue a file of which the other side has a part. Only for ZMODEM.
    bool resume = false;
  };

  /// The thread starts with the first call of receive(), take_output() or
  /// tick().
  /// @param options  The settings.
  /// @param notify   A function that the thread calls if it has data for the
  ///                 host, or if it ends. The owner then does the work of the
  ///                 session in its own thread.
  ModemTransfer(Options options, std::function<void()> notify);
  /// Stop the thread and wait for its end.
  ~ModemTransfer() override;

  const Options& options() const { return options_; }
  const std::string& command() const override { return options_.command; }
  void receive(ByteView data) override;
  Bytes take_output(std::size_t size) override;
  Bytes take_rest() override;
  std::vector<File> files() const override { return files_; }
  void tick(Clock::time_point now) override;

  /// Return true if one transfer of the protocol can move many files.
  static bool moves_many(ModemProtocol protocol);
  /// Return the name of a protocol for the user.
  static std::string name(ModemProtocol protocol);
  /// Return the usual command of a UNIX host that starts the other side.
  /// @param send   True if this side sends.
  /// @param files  The names of the host files that the host sends, with
  ///               spaces between them. Some hosts need the name to receive
  ///               with XMODEM.
  static std::string usual_command(ModemProtocol protocol, bool send, const std::string& files);

 private:
  dmc_xfer* engine();
  struct Deleter {
    void operator()(dmc_xfer* transfer) const;
  };
  void update_sent(const std::string& now, std::size_t complete, bool running);
  void update_received(const std::string& now, bool running);

  Options options_;
  std::function<void()> notify_;
  std::vector<File> files_;
  bool started_ = false;
  bool stopped_ = false;
  std::unique_ptr<dmc_xfer, Deleter> transfer_;  ///< The last member, thus the thread ends first.
};

}  // namespace openpcomm
