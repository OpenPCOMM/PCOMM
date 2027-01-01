// SPDX-License-Identifier: AGPL-3.0-only
#include "data_job.h"

#include <utility>

#include "openpcomm/tcp_link.h"
#include "text.h"
#include "transfers.h"

namespace openpcomm {

namespace {

/// Counts the bytes of a different file.
class CountedFile final : public TransferFile {
 public:
  /// @param file   The file.
  /// @param count  Gets the number of bytes.
  CountedFile(std::unique_ptr<TransferFile> file, std::uint64_t& count) : file_(std::move(file)), count_(count) {
    count_ = 0;
  }
  std::optional<Bytes> read(std::size_t size) override {
    auto out = file_->read(size);
    count_ += out ? out->size() : 0;
    return out;
  }
  bool write(ByteView data) override {
    count_ += data.size();
    return file_->write(data);
  }
  bool close(bool good) override { return file_->close(good); }

 private:
  std::unique_ptr<TransferFile> file_;
  std::uint64_t& count_;
};

/// Return the names for the status window.
TransferItem item_of(const DataJob::Options& options) {
  const DataRequest& request = options.request;
  return {from_window(options.path), request.sql.empty() ? request.table : request.sql, {}};
}

}  // namespace

DataJob::DataJob(Session& session, Options options) : TransferJob(session, {item_of(options)}), options_(std::move(options)) {
  start_ = Clock::now();
  entries_[0].state = State::Running;
  connect();
}

/// Start the connection and the transfer.
void DataJob::connect() {
  const DataRequest& request = options_.request;
  std::unique_ptr<Link> link = std::make_unique<TcpLink>(request.host, static_cast<std::uint16_t>(request.port));
  tls_ = nullptr;
  if (request.secure) {
    TlsSettings settings = options_.tls;
    settings.start = TlsStart::Immediate;
    settings.trusted_certificate = request.trusted_certificate;
    auto secure = std::make_unique<TlsLink>(std::move(link), settings, request.host);
    tls_ = secure.get();
    link = std::move(secure);
  }
  link->set_window(options_.window, options_.message);
  DatabaseLogin login;
  login.database = request.database;
  login.user = request.user;
  login.password = options_.password;
  login.collection = request.collection;
  transfer_ = DataTransfer::make(
      options_.send, request, std::make_unique<Database>(std::move(link), std::move(login)),
      [this](std::string& cause) -> std::unique_ptr<TransferFile> {
        auto file = LocalFile::open(options_.path, options_.send ? LocalFile::Mode::Read : LocalFile::Mode::Replace, cause);
        return file == nullptr ? nullptr : std::make_unique<CountedFile>(std::move(file), bytes_);
      });
  transfer_->start();
}

void DataJob::finish(State state, std::string message) {
  entries_[0].state = state;
  entries_[0].message = std::move(message);
  current_ = 1;
  asks_ = false;
  options_.password.clear();
  tls_ = nullptr;
  transfer_.reset();
}

bool DataJob::tick(Clock::time_point now) {
  if (finished() || asks_) {
    return false;
  }
  transfer_->run(now);
  Entry& entry = entries_[0];
  entry.bytes = bytes_;
  entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_);
  const std::string rows = std::to_string(transfer_->rows()) + (transfer_->rows() == 1 ? " row" : " rows");
  if (!transfer_->finished()) {
    entry.message = transfer_->step() + (transfer_->rows() == 0 ? "." : ": " + rows + ".");
    return false;
  }
  if (transfer_->good()) {
    finish(State::Complete, rows + (transfer_->rows() == 1 ? " is complete." : " are complete."));
    return true;
  }
  if (tls_ != nullptr && is_certificate_problem(tls_->problem())) {
    problem_ = tls_->problem();
    info_ = tls_->info();
    asks_ = true;
    entry.message = "The certificate of the host has a problem.";
    return true;
  }
  const std::string sent = options_.send && transfer_->rows() > 0 ? " The table already has " + rows + " of the file." : "";
  finish(State::Failed, transfer_->error() + sent);
  return true;
}

void DataJob::answer(bool trust) {
  if (!asks_) {
    return;
  }
  asks_ = false;
  if (!trust) {
    finish(State::Failed, problem_text(problem_, options_.request.host));
    return;
  }
  start_ = Clock::now();  // The time of the question is not a part of the transfer.
  options_.request.trusted_certificate = info_.certificate.fingerprint;
  connect();
}

void DataJob::stop() {
  if (transfer_ != nullptr) {
    transfer_->stop();
  }
  if (asks_) {
    answer(false);
  }
}

}  // namespace openpcomm
