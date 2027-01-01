// SPDX-License-Identifier: AGPL-3.0-only
// Transfers files in the background of a session.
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

/// The work of one transfer command: some files and their states. The session
/// continues to do all the work. The owner calls tick() some times each
/// second, and also after the session gets data.
class TransferJob {
 public:
  using Clock = Session::Clock;
  enum class State : std::uint8_t { Waiting, Running, Complete, Failed };
  /// A file and its state.
  struct Entry {
    TransferItem item;
    State state = State::Waiting;
    std::uint64_t bytes = 0;
    std::chrono::milliseconds time{0};
    std::string message = {};  ///< The text of the host, or the cause of an error.
  };

  virtual ~TransferJob() = default;
  TransferJob(const TransferJob&) = delete;
  TransferJob& operator=(const TransferJob&) = delete;

  /// Continue the work.
  /// @param now  The time.
  /// @return True if the state of a file changed.
  virtual bool tick(Clock::time_point now) = 0;
  /// Stop the transfer that operates, and do not start the other ones.
  virtual void stop();

  /// Return the files. There is a minimum of one.
  const std::vector<Entry>& entries() const { return entries_; }
  /// Return the place of the file that operates, or that is the next one.
  std::size_t current() const { return current_; }
  /// Return true if all files are complete or have an error.
  virtual bool finished() const { return current_ == entries_.size(); }
  /// Return the number of files with a state.
  std::size_t count(State state) const;

 protected:
  /// @param session  The session. It must live longer than the job.
  /// @param items    The files.
  TransferJob(Session& session, const std::vector<TransferItem>& items);
  /// Do not start the files that wait.
  void end_others(const std::string& cause);

  static constexpr const char* kStopped = "You stopped the transfer.";
  static constexpr const char* kNotReady = "The session is not ready for a transfer.";
  static constexpr const char* kNoConnection = "The connection ended.";

  Session& session_;
  std::vector<Entry> entries_;
  std::size_t current_ = 0;
  Clock::time_point start_{};  ///< When the file started, or when it can start.
  bool stopped_ = false;
};

/// Transfers one file after the other. Each file has its own transfer.
class TransferQueue final : public TransferJob {
 public:
  /// Makes the transfer for a file. It returns nullptr and gives the cause
  /// if the program cannot open the file.
  using Maker = std::function<std::unique_ptr<FileTransfer>(const TransferItem& item, std::string& cause)>;

  /// @param session  The session. It must live longer than the queue.
  /// @param items    The files.
  /// @param maker    The function that makes each transfer.
  /// @param pause    The time between two files.
  TransferQueue(Session& session, const std::vector<TransferItem>& items, Maker maker, std::chrono::milliseconds pause);

  bool tick(Clock::time_point now) override;

 private:
  void start(Clock::time_point now);

  Maker maker_;
  std::chrono::milliseconds pause_;
};

/// Transfers all files with one StreamTransfer. The host can add files.
class TransferBatch final : public TransferJob {
 public:
  /// Start the transfer.
  /// @param session   The session. It must live longer than the batch.
  /// @param items     The files. For files that the host selects, this is one
  ///                  item that shows until the first file comes.
  /// @param transfer  The transfer.
  TransferBatch(Session& session, const std::vector<TransferItem>& items, std::unique_ptr<StreamTransfer> transfer);

  bool tick(Clock::time_point now) override;
  bool finished() const override { return finished_; }

 private:
  bool update(const std::vector<StreamTransfer::File>& files, Clock::time_point now);
  void end(const FileTransfer* transfer);

  bool finished_ = false;
};

}  // namespace openpcomm
