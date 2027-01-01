// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer_queue.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

// ---------------------------------------------------------------------------
// TransferJob

TransferJob::TransferJob(Session& session, const std::vector<TransferItem>& items) : session_(session) {
  for (const TransferItem& item : items) {
    entries_.push_back({item});
  }
}

std::size_t TransferJob::count(State state) const {
  return static_cast<std::size_t>(std::ranges::count(entries_, state, &Entry::state));
}

void TransferJob::end_others(const std::string& cause) {
  for (; current_ < entries_.size(); ++current_) {
    entries_[current_].state = State::Failed;
    entries_[current_].message = cause;
  }
}

void TransferJob::stop() {
  stopped_ = true;
  if (!finished() && entries_[current_].state == State::Waiting && !session_.is_transferring()) {
    end_others(kStopped);
  } else if (session_.transfer() != nullptr) {
    session_.transfer()->stop();
  }
}

// ---------------------------------------------------------------------------
// TransferQueue

TransferQueue::TransferQueue(Session& session, const std::vector<TransferItem>& items, Maker maker,
                             std::chrono::milliseconds pause)
    : TransferJob(session, items), maker_(std::move(maker)), pause_(pause) {}

/// Start the transfer of the next file.
void TransferQueue::start(Clock::time_point now) {
  Entry& entry = entries_[current_];
  start_ = now;
  auto transfer = maker_(entry.item, entry.message);
  const bool made = transfer != nullptr;
  if (made && session_.start_transfer(std::move(transfer))) {
    entry.state = State::Running;
    return;
  }
  entry.state = State::Failed;
  ++current_;
  if (made) {
    entry.message = kNotReady;
    end_others(entry.message);
  }
}

bool TransferQueue::tick(Clock::time_point now) {
  if (finished()) {
    return false;
  }
  Entry& entry = entries_[current_];
  if (entry.state == State::Waiting) {
    if (now < start_) {
      return false;
    }
    start(now);
    return true;
  }
  const FileTransfer* const running = session_.transfer();
  entry.bytes = running == nullptr ? entry.bytes : running->bytes();
  entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_);
  if (running != nullptr && !running->finished()) {
    return false;
  }
  const auto transfer = session_.take_transfer();
  const bool good = transfer != nullptr && transfer->state() == FileTransfer::State::Complete;
  entry.state = good ? State::Complete : State::Failed;
  entry.message = transfer == nullptr ? std::string(kNoConnection) : transfer->message();
  ++current_;
  start_ = now + pause_;
  if (stopped_) {
    end_others(kStopped);
  } else if (transfer == nullptr || transfer->lost()) {
    end_others("The transfer did not start.");
  }
  return true;
}

// ---------------------------------------------------------------------------
// TransferBatch

TransferBatch::TransferBatch(Session& session, const std::vector<TransferItem>& items,
                             std::unique_ptr<StreamTransfer> transfer)
    : TransferJob(session, items) {
  if (!session.start_transfer(std::move(transfer))) {
    finished_ = true;
    end_others(kNotReady);
  }
}

/// Copy the state of the files.
/// @return True if a file started or ended.
bool TransferBatch::update(const std::vector<StreamTransfer::File>& files, Clock::time_point now) {
  bool changed = false;
  for (std::size_t i = current_; i < files.size(); ++i) {
    const StreamTransfer::File& file = files[i];
    const bool ended = file.complete || file.skipped;
    if (!ended && file.bytes == 0 && i > current_) {
      break;  // This file waits.
    }
    if (i == entries_.size()) {
      entries_.emplace_back();
    }
    Entry& entry = entries_[i];
    entry.item.local = file.local.empty() ? entry.item.local : file.local;
    entry.item.host = file.host;
    entry.bytes = file.bytes;
    entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_);
    if (entry.state == State::Waiting && (ended || file.bytes > 0)) {
      entry.state = State::Running;
      changed = true;
    }
    if (!ended) {
      break;
    }
    entry.state = file.complete ? State::Complete : State::Failed;
    entry.message = file.complete ? "" : "The host did not want the file.";
    start_ = now;
    ++current_;
    changed = true;
  }
  return changed;
}

/// Use the result of the transfer for the files that are not complete.
/// @param transfer  The transfer, or nullptr if the session ended it.
void TransferBatch::end(const FileTransfer* transfer) {
  finished_ = true;
  if (transfer == nullptr) {
    end_others(kNoConnection);
  } else if (transfer->state() == FileTransfer::State::Failed) {
    if (current_ == entries_.size()) {
      entries_.emplace_back();  // The error came after the last file.
    }
    end_others(transfer->message());
  } else {
    end_others("The host sent no file.");
  }
}

bool TransferBatch::tick(Clock::time_point now) {
  if (finished_) {
    return false;
  }
  if (start_ == Clock::time_point{}) {
    start_ = now;
  }
  const auto* const running = dynamic_cast<const StreamTransfer*>(session_.transfer());
  const bool changed = running != nullptr && update(running->files(), now);
  if (running != nullptr && !running->finished()) {
    return changed;
  }
  end(session_.take_transfer().get());
  return true;
}

}  // namespace openpcomm
