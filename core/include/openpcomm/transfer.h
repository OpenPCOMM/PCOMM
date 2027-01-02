// SPDX-License-Identifier: AGPL-3.0-only
// The parts that are the same for all file transfers.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The file on this computer. The owner of a transfer makes it, thus the
/// transfer does not know where the data is.
class TransferFile {
 public:
  virtual ~TransferFile() = default;
  /// Read the next bytes.
  /// @param size  The largest number of bytes.
  /// @return No bytes at the end of the file, and no value for an error.
  virtual std::optional<Bytes> read(std::size_t size) = 0;
  /// Add bytes to the end.
  /// @return False if there is an error.
  virtual bool write(ByteView data) = 0;
  /// Close the file. The transfer calls it one time.
  /// @param good  True if the transfer is complete. Else a new file is not
  ///              necessary.
  /// @return False if there is an error.
  virtual bool close(bool good) = 0;
};

/// A transfer of one file. No function waits: the session gives it the data
/// from the host, and calls tick() some times each second.
class FileTransfer {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State : std::uint8_t {
    Waiting,   ///< The host did not answer yet.
    Running,   ///< Data moves.
    Stopping,  ///< The user stopped it, and the host does not know this yet.
    Complete,
    Failed,    ///< message() has the cause.
  };

  virtual ~FileTransfer() = default;
  FileTransfer(const FileTransfer&) = delete;
  FileTransfer& operator=(const FileTransfer&) = delete;

  State state() const { return state_; }
  bool finished() const { return state_ == State::Complete || state_ == State::Failed; }
  /// Return the number of bytes of the file that moved.
  std::uint64_t bytes() const { return bytes_; }
  /// Return the text of the host, or the cause of an error.
  const std::string& message() const { return message_; }

  /// Stop the transfer at the next message of the host. A second call ends
  /// it immediately.
  void stop();
  /// End the transfer now, because of an error.
  /// @param cause  The text for the user.
  void fail(const std::string& cause);
  /// End the transfer now, because the host is lost or does not answer.
  /// @param cause  The text for the user.
  void lose(const std::string& cause);
  /// Return true if the transfer ended because the host is lost or did not
  /// answer. Then a transfer of the next file is not possible.
  bool lost() const { return lost_; }
  /// Give the file to a different library that does the transfer. Do not use
  /// this object after that.
  std::unique_ptr<TransferFile> take_file() { return std::move(file_); }
  /// Examine the time.
  /// @param now  The time.
  virtual void tick(Clock::time_point now);

 protected:
  /// @param file     The file on this computer, or nullptr if the derived
  ///                 class opens the files.
  /// @param timeout  The longest time without an answer. 0 is no limit.
  FileTransfer(std::unique_ptr<TransferFile> file, std::chrono::seconds timeout)
      : file_(std::move(file)), timeout_(timeout) {}

  /// Learn that the host answered.
  void answered() { active_ = true; }
  /// Learn that the host accepted the command.
  void start();
  /// End the transfer without an error.
  /// @param message  The text of the host.
  void complete(const std::string& message);
  /// Read from the file, and count the bytes.
  /// @return No value for an error, and after the end of the transfer.
  std::optional<Bytes> read(std::size_t size);
  /// Write to the file, and count the bytes.
  /// @return False for an error, and after the end of the transfer.
  bool write(ByteView data);
  /// Set the number of bytes that moved, if the derived class counts them.
  void set_bytes(std::uint64_t bytes) { bytes_ = bytes; }

 private:
  void end(State state, const std::string& message);

  std::unique_ptr<TransferFile> file_;
  std::chrono::seconds timeout_;
  State state_ = State::Waiting;
  std::uint64_t bytes_ = 0;
  std::string message_;
  bool lost_ = false;
  bool active_ = true;  ///< True if the host answered after the last tick().
  Clock::time_point last_{};
};

}  // namespace openpcomm
