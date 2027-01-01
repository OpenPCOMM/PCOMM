// SPDX-License-Identifier: AGPL-3.0-only
// A connection to a database that does SQL statements with DRDA.
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/ddm.h"
#include "openpcomm/drda_data.h"
#include "openpcomm/link.h"
#include "openpcomm/sql_types.h"

namespace openpcomm {

/// The data that the server needs before it does statements.
struct DatabaseLogin {
  std::string database;  ///< The name of the relational database.
  std::string user;
  std::string password;
  /// The library and the name of the package. Db2 needs a package for each
  /// program, and the program makes it if it is not there.
  std::string collection = "QGPL";
  std::string package = "OPENPCOMM";
  /// The name of this program for the server: three letters and the version.
  /// Some servers permit only the programs that they know.
  std::string product = "OPC01000";
};

/// Gets the results of a query.
class QueryListener {
 public:
  virtual ~QueryListener() = default;
  /// Get the columns, before the first row.
  /// @return False to stop the query.
  virtual bool on_columns(const std::vector<SqlColumn>& columns) = 0;
  /// Get a row.
  /// @return False to stop the query.
  virtual bool on_row(const SqlRow& row) = 0;
};

/// Does SQL statements, one after the other. No function waits for the
/// server: the owner calls run() again and again.
class Database {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State : std::uint8_t {
    Closed,
    Starting,  ///< The program connects and sends the password.
    Ready,     ///< The next statement can start.
    Busy,      ///< A statement operates.
    Failed,    ///< The connection ended. Refer to error().
  };

  /// @param link   The connection to the server.
  /// @param login  The names and the password.
  Database(std::unique_ptr<Link> link, DatabaseLogin login);

  /// Start the connection.
  void open();
  /// End the connection. The server then removes the changes that are not
  /// complete.
  void close();
  /// Move the data that is ready.
  void run(Clock::time_point now);

  State state() const { return state_; }
  /// Return the cause of a problem with the connection.
  const std::string& error() const { return error_; }
  /// Return the result of the last statement. It is complete when the state
  /// is Ready again.
  const SqlResult& result() const { return result_; }
  /// Return the product of the server, for example QSQ07040.
  const std::string& server() const { return server_; }

  /// Set the CCSID for columns with bytes that are not text. With
  /// CcsidDecoder::kBinary, the program gives hexadecimal digits.
  void set_binary_ccsid(int ccsid) { binary_ccsid_ = ccsid; }

  /// Do a statement that has no rows.
  void execute(const std::string& sql);
  /// Do a query.
  /// @param sql       The statement SELECT.
  /// @param listener  Gets the rows. It must live until the end of the query.
  /// @param rows      False to get only the columns.
  void query(const std::string& sql, QueryListener& listener, bool rows = true);
  /// Prepare a statement with parameters.
  /// @param sql      The statement. Each column has a question mark.
  /// @param columns  The columns that get the values.
  void prepare(const std::string& sql, const std::vector<SqlColumn>& columns);
  /// Do the prepared statement one time for each row. The function result()
  /// then gives the first error.
  /// @param rows   The rows.
  /// @return -1, or the column of the first value that is not correct. Then
  ///         the program does not send the rows.
  int execute(const std::vector<SqlRow>& rows);
  /// Return the number of rows that the last execute() completed.
  std::size_t completed() const { return completed_; }
  /// Make the changes permanent.
  void commit();

  /// The longest time without an answer. A query can need much time.
  static constexpr std::chrono::minutes kAnswerTime{10};
  static constexpr std::chrono::seconds kStartTime{60};

 private:
  enum class Step : std::uint8_t { Attributes, Login, Statement, Bind, Query, CloseQuery, Rows, Commit };

  void start(Step step, DdmWriter& chain);
  void send(DdmWriter& chain);
  void sign_on();
  void log_in();
  void send_statement();
  void bind_package();
  void continue_query();
  void on_message(const DdmMessage& message);
  void on_reply(const DdmMessage& message);
  void on_sql_state(const DdmMessage& message);
  void on_query_data(const DdmMessage& message);
  void on_end_of_chain();
  void finish();
  void fail(const std::string& cause);
  void add_package(DdmWriter& out, int section) const;
  void add_sql(DdmWriter& out, const std::string& sql) const;
  void add_query_block(DdmWriter& out) const;

  std::unique_ptr<Link> link_;
  DatabaseLogin login_;
  State state_ = State::Closed;
  Step step_ = Step::Attributes;
  std::string error_;
  std::string server_;
  DdmReader reader_;
  DrdaEnvironment environment_;
  int binary_ccsid_ = CcsidDecoder::kBinary;
  Clock::time_point last_data_{};
  bool canceled_ = false;  ///< True after the server removed the changes that are not complete.
  bool sent_ = false;  ///< True after data went to the server, until run() sets the time.

  // The statement that operates.
  enum class Kind : std::uint8_t { Execute, Query, Columns, Prepare };
  Kind kind_ = Kind::Execute;
  std::string sql_;
  SqlResult result_;
  bool bound_ = false;  ///< True after the program made the package.
  QueryListener* listener_ = nullptr;
  std::vector<SqlColumn> columns_;
  DrdaRows rows_;
  SqlRow row_;
  std::uint64_t query_ = 0;  ///< The number that the server gave to the query.
  bool query_open_ = false;
  bool stop_query_ = false;
  std::unique_ptr<DrdaParameters> parameters_;
  std::size_t completed_ = 0;
};

}  // namespace openpcomm
