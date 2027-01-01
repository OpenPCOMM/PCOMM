// SPDX-License-Identifier: AGPL-3.0-only
// File transfers that use the line of a VT session, for example ZMODEM.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/transfer.h"

namespace openpcomm {

/// The protocols for file transfer of a VT session.
enum class ModemProtocol : std::uint8_t { Xmodem, Xmodem1k, Ymodem, YmodemG, Zmodem, Kermit };

/// A transfer that gets all the bytes of the host, and that sends its own
/// bytes. One transfer can move many files, and the host can select the
/// names. The transfer opens the files itself.
class StreamTransfer : public FileTransfer {
 public:
  /// One file that moved or that moves now.
  struct File {
    std::string local;  ///< The path on this computer, or an empty text if the transfer does not know it yet.
    std::string host;   ///< The name that the host gets or that the host gave.
    std::uint64_t bytes = 0;
    std::optional<std::uint64_t> size = {};
    bool complete = false;
    bool skipped = false;  ///< The other side did not want the file.
  };

  StreamTransfer() : FileTransfer(nullptr, std::chrono::seconds(0)) {}

  /// Return the command that starts the program of the host, or an empty
  /// text if the user started it.
  virtual const std::string& command() const = 0;
  /// Use bytes from the host.
  virtual void receive(ByteView data) = 0;
  /// Return the next bytes for the host.
  /// @param size  The largest number of bytes.
  virtual Bytes take_output(std::size_t size) = 0;
  /// Return the bytes that came after the end of the transfer. They are for
  /// the screen.
  virtual Bytes take_rest() = 0;
  /// Return the files in the sequence of the transfer. The last one can be
  /// incomplete.
  virtual std::vector<File> files() const = 0;
};

/// Finds the start of a ZMODEM transfer in the text of a host. Its first
/// bytes are `**`, CAN, `B` and the number of the message: `00` if the host
/// waits to send, and `01` if it waits to receive.
class ZmodemDetector {
 public:
  enum class Request : std::uint8_t { None, HostSends, HostReceives };

  /// Examine text. It can contain only a part of the start.
  /// @param text  The text. The function removes the start and the bytes
  ///              after it, and keeps them.
  void examine(Bytes& text);
  /// Return the request of the host.
  Request request() const { return request_; }
  /// Keep more bytes after the start.
  void add(ByteView data);
  /// Forget the request.
  /// @return The bytes from the start of the transfer.
  Bytes take();

 private:
  Request request_ = Request::None;
  std::size_t matched_ = 0;  ///< The number of bytes of the start that came.
  Bytes data_;
};

}  // namespace openpcomm
