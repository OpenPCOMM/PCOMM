// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer.h"

#include <utility>

namespace openpcomm {

void FileTransfer::stop() {
  if (state_ == State::Stopping) {
    fail("You stopped the transfer.");
  } else if (!finished()) {
    state_ = State::Stopping;
  }
}

void FileTransfer::fail(const std::string& cause) { end(State::Failed, cause); }

void FileTransfer::lose(const std::string& cause) {
  lost_ = lost_ || !finished();
  fail(cause);
}

void FileTransfer::tick(Clock::time_point now) {
  if (finished()) {
    return;
  }
  if (std::exchange(active_, false)) {
    last_ = now;
  } else if (timeout_.count() > 0 && now - last_ >= timeout_) {
    lose(state_ == State::Waiting    ? "The host did not start the transfer."
         : state_ == State::Stopping ? "You stopped the transfer."
                                     : "The host does not answer.");
  }
}

void FileTransfer::start() {
  if (state_ == State::Waiting) {
    state_ = State::Running;
  }
}

void FileTransfer::complete(const std::string& message) { end(State::Complete, message); }

std::optional<Bytes> FileTransfer::read(std::size_t size) {
  // The host can send more requests after the end. The file is closed then.
  auto out = finished() ? std::nullopt : file_->read(size);
  bytes_ += out ? out->size() : 0;
  return out;
}

bool FileTransfer::write(ByteView data) {
  if (finished()) {
    return false;
  }
  bytes_ += data.size();
  return data.empty() || file_->write(data);
}

/// Close the file and keep the result.
void FileTransfer::end(State state, const std::string& message) {
  if (finished()) {
    return;
  }
  state_ = state;
  message_ = message;
  if (file_ != nullptr && !file_->close(state == State::Complete) && state == State::Complete) {
    state_ = State::Failed;
    message_ = "The program cannot write the file.";
  }
}

}  // namespace openpcomm
