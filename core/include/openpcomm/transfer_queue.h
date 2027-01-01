// SPDX-License-Identifier: AGPL-3.0-only
// Transfers a list of files in the background of a session.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/session.h"
#include "openpcomm/transfer.h"
#include "openpcomm/transfer_settings.h"

namespace openpcomm {

/// Transfers one file after the other. The session continues to do all the
/// work. The owner calls tick() some times each second, and also after the
/// session gets data.
class TransferQueue {
 public:
  using Clock = Session::Clock;
  /// Makes the transfer for a file. It returns nullptr and gives the cause
  /// if the program cannot open the file.
  using Maker = std::function<std::unique_ptr<FileTransfer>(const TransferItem& item, std::string& cause)>;

  enum class State : std::uint8_t { Waiting, Running, Complete, Failed };
  /// A file and its state.
  struct Entry {
    TransferItem item;
    State state = State::Waiting;
    std::uint64_t bytes = 0;
    std::chrono::milliseconds time{0};
    std::string message = {};  ///< The text of the host, or the cause of an error.
  };

  /// @param session  The session. It must live longer than the queue.
  /// @param items    The files.
  /// @param maker    The function that makes each transfer.
  /// @param pause    The time between two files.
  TransferQueue(Session& session, const std::vector<TransferItem>& items, Maker maker, std::chrono::milliseconds pause);

  /// Continue the work.
  /// @param now  The time.
  /// @return True if the state of a file changed.
  bool tick(Clock::time_point now);
  /// Stop the transfer that operates, and do not start the other ones.
  void stop();

  const std::vector<Entry>& entries() const { return entries_; }
  /// Return the place of the file that operates, or that is the next one.
  std::size_t current() const { return current_; }
  /// Return true if all files are complete or have an error.
  bool finished() const { return current_ == entries_.size(); }
  /// Return the number of files with a state.
  std::size_t count(State state) const;

 private:
  void start(Clock::time_point now);
  void end_others(const std::string& cause);

  Session& session_;
  Maker maker_;
  std::chrono::milliseconds pause_;
  std::vector<Entry> entries_;
  std::size_t current_ = 0;
  Clock::time_point start_{};  ///< When the file started, or when it can start.
  bool stopped_ = false;
};

}  // namespace openpcomm
