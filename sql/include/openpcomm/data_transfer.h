// SPDX-License-Identifier: AGPL-3.0-only
// Moves rows between a table of Db2 for i and a file.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/data_request.h"
#include "openpcomm/database.h"
#include "openpcomm/table_file.h"

namespace openpcomm {

/// A transfer of one table. No function waits: the owner calls run() again
/// and again until the transfer is finished.
class DataTransfer {
 public:
  using Clock = Database::Clock;
  /// Opens the file. It returns a null pointer and gives the cause if there
  /// is an error.
  using FileOpener = std::function<std::unique_ptr<TransferFile>(std::string& cause)>;

  /// Make a transfer.
  /// @param send      True to send the file to the table.
  /// @param request   The settings.
  /// @param database  The connection. It must not be open.
  /// @param opener    The function that opens the file. A transfer that
  ///                  makes a table calls it two times.
  static std::unique_ptr<DataTransfer> make(bool send, DataRequest request, std::unique_ptr<Database> database,
                                            FileOpener opener);
  virtual ~DataTransfer() = default;

  /// Start the connection.
  void start();
  /// Continue the work.
  /// @param now  The time.
  void run(Clock::time_point now);
  /// Stop the transfer.
  void stop();

  bool finished() const { return finished_; }
  /// Return true if the transfer is complete without an error.
  bool good() const { return finished_ && error_.empty(); }
  /// Return the cause of an error, or an empty text.
  const std::string& error() const { return error_; }
  /// Return the number of rows that are complete.
  std::size_t rows() const { return rows_; }
  /// Return a text about the work at this time.
  const std::string& step() const { return step_; }

 protected:
  DataTransfer(DataRequest request, std::unique_ptr<Database> database, FileOpener opener);

  /// Start the next statement. The function operates each time that the
  /// database is ready.
  virtual void next_statement() = 0;
  /// Return the cause of an error of the last statement.
  virtual std::string statement_error() const { return database_->result().message(); }
  /// Open the file.
  /// @return False if there is an error.
  bool open_file();
  /// End the transfer.
  /// @param error  The cause, or an empty text if all is good.
  void finish(std::string error);

  DataRequest request_;
  std::unique_ptr<Database> database_;
  std::unique_ptr<TransferFile> file_;
  std::string step_ = "Connecting to the system";
  std::size_t rows_ = 0;

 private:
  FileOpener opener_;
  std::string error_;
  bool finished_ = false;
};

}  // namespace openpcomm
