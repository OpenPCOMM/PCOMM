// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/data_transfer.h"

#include <algorithm>

namespace openpcomm {

namespace {

/// Writes the rows of a query to a file.
class ReceiveData final : public DataTransfer, private QueryListener {
 public:
  ReceiveData(DataRequest request, std::unique_ptr<Database> database, FileOpener opener)
      : DataTransfer(std::move(request), std::move(database), std::move(opener)) {}

 protected:
  void next_statement() override {
    if (stage_ == Stage::Alias) {
      stage_ = Stage::Query;
      if (const std::string alias = request_.alias_statement(); !alias.empty()) {
        database_->execute(alias);
        return;
      }
    }
    if (stage_ == Stage::Query) {
      stage_ = Stage::End;
      step_ = "The system does the query";
      database_->query(request_.select(), *this);
      return;
    }
    finish(!problem_.empty() ? problem_ : writer_->end() ? "" : writer_->error());
  }

 private:
  enum class Stage { Alias, Query, End };

  bool on_columns(const std::vector<SqlColumn>& columns) override {
    if (!open_file()) {
      problem_ = "The file is not open.";
      return false;
    }
    writer_ = TableWriter::make(request_.format, *file_);
    writer_->begin(columns);
    step_ = "Receiving rows";
    return writer_->error().empty();
  }

  bool on_row(const SqlRow& row) override {
    writer_->row(row);
    ++rows_;
    return writer_->error().empty();
  }

  Stage stage_ = Stage::Alias;
  std::unique_ptr<TableWriter> writer_;
  std::string problem_;
};

/// Adds the rows of a file to a table.
class SendData final : public DataTransfer, private QueryListener {
 public:
  SendData(DataRequest request, std::unique_ptr<Database> database, FileOpener opener)
      : DataTransfer(std::move(request), std::move(database), std::move(opener)) {}

 protected:
  void next_statement() override {
    while (true) {
      switch (stage_) {
        case Stage::Alias:
          stage_ = Stage::Create;
          if (const std::string alias = request_.alias_statement(); !alias.empty()) {
            database_->execute(alias);
            return;
          }
          break;
        case Stage::Create:
          stage_ = Stage::Describe;
          if (request_.action == TableAction::Create) {
            create_table();
            return;
          }
          break;
        case Stage::Describe:
          stage_ = Stage::Read;
          step_ = "Reading the columns of the table";
          database_->query("SELECT * FROM " + request_.table_sql(), *this, false);
          return;
        case Stage::Read:
          stage_ = request_.action == TableAction::Replace ? Stage::Delete : Stage::Prepare;
          if (!start_reader()) {
            return;
          }
          break;
        case Stage::Delete:
          stage_ = Stage::Prepare;
          step_ = "Deleting the old rows";
          database_->execute("DELETE FROM " + request_.table_sql());
          return;
        case Stage::Prepare:
          stage_ = Stage::Rows;
          step_ = "Sending rows";
          database_->prepare(request_.insert(columns_), columns_);
          return;
        case Stage::Rows:
          rows_ += database_->completed();
          if (send_rows()) {
            return;
          }
          stage_ = Stage::End;
          database_->commit();
          return;
        case Stage::End:
          finish("");
          return;
      }
    }
  }

  std::string statement_error() const override {
    const std::string text = DataTransfer::statement_error();
    // The first row with the error is the one after the complete rows.
    return stage_ == Stage::Rows && !batch_.empty()
               ? "Row " + std::to_string(rows_ + database_->completed() + 1) + " of the data: " + text
               : text;
  }

 private:
  enum class Stage { Alias, Create, Describe, Read, Delete, Prepare, Rows, End };
  static constexpr std::size_t kMostRows = 500;       ///< The rows in one message.
  static constexpr std::size_t kMostBytes = 262144;  ///< About the longest message.

  bool on_columns(const std::vector<SqlColumn>& columns) override {
    columns_ = columns;
    return true;
  }
  bool on_row(const SqlRow&) override { return false; }

  /// Find the types of the columns in the complete file, and make a table.
  void create_table() {
    step_ = "Reading the file";
    if (request_.format.format == TableFormat::Fixed) {
      finish("A file with a fixed width for each column does not contain the columns. Use a table that exists.");
      return;
    }
    if (!open_reader({})) {
      return;
    }
    ColumnFinder finder(request_.format.decimal);
    SqlRow row;
    while (reader_->next(row)) {
      finder.add(row);
    }
    if (!reader_->error().empty()) {
      finish(reader_->error());
      return;
    }
    const auto columns = finder.columns(reader_->names());
    reader_.reset();
    file_->close(true);
    file_.reset();
    if (columns.empty()) {
      finish("The file has no rows.");
      return;
    }
    step_ = "Making the table";
    database_->execute(request_.create(columns));
  }

  /// Open the file and make its reader.
  bool open_reader(const std::vector<SqlColumn>& columns) {
    if (!open_file()) {
      return false;
    }
    reader_ = TableReader::make(request_.format, columns, *file_);
    if (!reader_) {
      finish("The program cannot read this type of file. Save it as a CSV file first.");
      return false;
    }
    return true;
  }

  /// Open the file and read its first row. The names in the file select the
  /// columns of the table. Without the names, the sequence is that of the table.
  bool start_reader() {
    if (!open_reader(columns_)) {
      return false;
    }
    more_ = reader_->next(next_row_);
    if (!reader_->error().empty()) {
      finish(reader_->error());
      return false;
    }
    if (reader_->names().empty() || request_.format.format == TableFormat::Fixed || request_.action == TableAction::Create) {
      if (more_ && next_row_.size() < columns_.size()) {
        columns_.resize(next_row_.size());
      }
      return true;
    }
    std::vector<SqlColumn> selected;
    for (const auto& name : reader_->names()) {
      const auto same = [&name](const SqlColumn& column) {
        return std::ranges::equal(column.name, name, [](char a, char b) {
          const auto upper = [](char c) { return c >= 'a' && c <= 'z' ? c - 0x20 : c; };
          return upper(a) == upper(b);
        });
      };
      const auto found = std::ranges::find_if(columns_, same);
      if (found == columns_.end()) {
        finish("The table does not have the column " + name + ", which is in the first row of the file.");
        return false;
      }
      selected.push_back(*found);
    }
    columns_ = std::move(selected);
    return true;
  }

  /// Send the next part of the file.
  /// @return False if all rows are sent.
  bool send_rows() {
    batch_.clear();
    for (std::size_t bytes = 0; more_ && batch_.size() < kMostRows && bytes < kMostBytes;) {
      const std::size_t number = rows_ + batch_.size() + 1;
      // Empty fields at the end of a row are not always in the file.
      const bool longer = next_row_.size() > columns_.size();
      if (longer && std::any_of(next_row_.begin() + static_cast<std::ptrdiff_t>(columns_.size()), next_row_.end(),
                                [](const SqlValue& value) { return value && !value->empty(); })) {
        finish("Row " + std::to_string(number) + " of the data has more values than the table has columns.");
        return true;
      }
      next_row_.resize(columns_.size());
      for (std::size_t i = 0; i < columns_.size(); ++i) {
        to_sql_value(next_row_[i], columns_[i], request_.format.decimal);
        bytes += next_row_[i] ? next_row_[i]->size() + 8 : 8;
      }
      batch_.push_back(std::move(next_row_));
      next_row_ = {};
      more_ = reader_->next(next_row_);
    }
    if (!reader_->error().empty()) {
      finish(reader_->error());
      return true;
    }
    if (batch_.empty()) {
      return false;
    }
    if (const int column = database_->execute(batch_); column >= 0) {
      const auto place = static_cast<std::size_t>(column);
      const auto bad = std::ranges::find_if(batch_, [&](const SqlRow& row) {
        Bytes ignored;
        return DrdaParameters(columns_).write(row, ignored) >= 0;
      });
      finish("Row " + std::to_string(rows_ + static_cast<std::size_t>(bad - batch_.begin()) + 1) +
             " of the data: the value " + bad->at(place).value_or("") + " is not correct for the column " +
             columns_[place].name + ".");
    }
    return true;
  }

  Stage stage_ = Stage::Alias;
  std::vector<SqlColumn> columns_;
  std::unique_ptr<TableReader> reader_;
  SqlRow next_row_;
  bool more_ = false;  ///< True if next_row_ has a row.
  std::vector<SqlRow> batch_;
};

}  // namespace

std::unique_ptr<DataTransfer> DataTransfer::make(bool send, DataRequest request, std::unique_ptr<Database> database,
                                                 FileOpener opener) {
  if (send) {
    return std::make_unique<SendData>(std::move(request), std::move(database), std::move(opener));
  }
  return std::make_unique<ReceiveData>(std::move(request), std::move(database), std::move(opener));
}

DataTransfer::DataTransfer(DataRequest request, std::unique_ptr<Database> database, FileOpener opener)
    : request_(std::move(request)), database_(std::move(database)), opener_(std::move(opener)) {
  database_->set_binary_ccsid(request_.binary_ccsid);
}

void DataTransfer::start() { database_->open(); }

void DataTransfer::run(Clock::time_point now) {
  if (finished_) {
    return;
  }
  database_->run(now);
  if (finished_) {
    return;
  }
  if (database_->state() == Database::State::Failed) {
    finish(database_->error());
  } else if (database_->state() == Database::State::Ready) {
    if (database_->result().failed()) {
      finish(statement_error());
    } else {
      next_statement();
    }
  }
}

void DataTransfer::stop() {
  if (!finished_) {
    finish("You stopped the transfer.");
  }
}

bool DataTransfer::open_file() {
  std::string cause;
  file_ = opener_(cause);
  if (!file_) {
    finish(cause);
  }
  return file_ != nullptr;
}

void DataTransfer::finish(std::string error) {
  if (finished_) {
    return;
  }
  finished_ = true;
  error_ = std::move(error);
  if (file_ && !file_->close(error_.empty()) && error_.empty()) {
    error_ = "The program could not write the file. Possibly the disk is full.";
  }
  database_->close();
}

}  // namespace openpcomm
