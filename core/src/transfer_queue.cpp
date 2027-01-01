// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer_queue.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

TransferQueue::TransferQueue(Session& session, const std::vector<TransferItem>& items, Maker maker,
                             std::chrono::milliseconds pause)
    : session_(session), maker_(std::move(maker)), pause_(pause) {
  for (const TransferItem& item : items) {
    entries_.push_back({item});
  }
}

std::size_t TransferQueue::count(State state) const {
  return static_cast<std::size_t>(std::ranges::count(entries_, state, &Entry::state));
}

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
    entry.message = "The session is not ready for a transfer.";
    end_others(entry.message);
  }
}

/// Do not start the files that wait.
void TransferQueue::end_others(const std::string& cause) {
  for (; current_ < entries_.size(); ++current_) {
    entries_[current_].state = State::Failed;
    entries_[current_].message = cause;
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
  entry.message = transfer == nullptr ? "The connection ended." : transfer->message();
  ++current_;
  start_ = now + pause_;
  if (stopped_) {
    end_others("You stopped the transfer.");
  } else if (transfer == nullptr || transfer->lost()) {
    end_others("The transfer did not start.");
  }
  return true;
}

void TransferQueue::stop() {
  stopped_ = true;
  if (!finished() && entries_[current_].state == State::Waiting) {
    end_others("You stopped the transfer.");
  } else if (session_.transfer() != nullptr) {
    session_.transfer()->stop();
  }
}

}  // namespace openpcomm
