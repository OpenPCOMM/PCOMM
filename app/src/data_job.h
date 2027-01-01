// SPDX-License-Identifier: AGPL-3.0-only
// The transfer of a table of Db2 for i, for the status window.
#pragma once

#include <afxwin.h>

#include <memory>
#include <string>

#include "openpcomm/data_transfer.h"
#include "openpcomm/tls_link.h"
#include "openpcomm/transfer_queue.h"

namespace openpcomm {

/// A transfer job that has its own connection to the database. The display
/// session continues at the same time.
class DataJob final : public TransferJob {
 public:
  /// What the job needs.
  struct Options {
    bool send = false;
    DataRequest request;
    std::string password;  ///< In UTF-8. The job keeps it only until the end.
    TlsSettings tls;       ///< The issuers and the certificate of the user.
    CString path;          ///< The full path of the file.
    HWND window = nullptr;  ///< Gets the message when there is data.
    UINT message = 0;
  };

  /// @param session  The session of the window.
  /// @param options  The settings. The function starts the connection.
  DataJob(Session& session, Options options);

  bool tick(Clock::time_point now) override;
  void stop() override;

  /// Return true if the user must decide about the certificate of the host.
  bool asks() const { return asks_; }
  /// Return the cause of the question.
  TlsProblem problem() const { return problem_; }
  const TlsInfo& info() const { return info_; }
  const std::string& host() const { return options_.request.host; }
  /// Give the answer to the question.
  /// @param trust  True to connect again and to trust the certificate.
  void answer(bool trust);

 private:
  void connect();
  void finish(State state, std::string message);

  Options options_;
  std::unique_ptr<DataTransfer> transfer_;
  TlsLink* tls_ = nullptr;  ///< The secure link, which the transfer owns, or nullptr.
  std::uint64_t bytes_ = 0;  ///< The size of the data that moved to or from the file.
  bool asks_ = false;
  TlsProblem problem_ = TlsProblem::None;
  TlsInfo info_;
};

}  // namespace openpcomm
