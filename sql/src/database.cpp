// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/database.h"

#include <algorithm>

#include "openpcomm/codepage.h"

namespace openpcomm {

namespace {

constexpr const char* kProgram = "OpenPCOMM";
constexpr std::uint64_t kUserAndPassword = 3;  ///< The security mechanism.
constexpr int kOldestSqlLevel = 7;
constexpr std::size_t kNameSize = 18;
constexpr std::string_view kToken = "OPCOMM01";  ///< Changes when the package changes.
constexpr std::uint64_t kQueryBlock = 65535;
constexpr std::uint64_t kMoreBlocks = 15;  ///< The server can send this number of blocks without a question.

// The sections of the package. Each one can have one prepared statement.
constexpr int kQuerySection = 1;
constexpr int kOtherSection = 2;
constexpr int kLastSection = 4;

// The values of the parameters of a package.
constexpr std::uint64_t kNoCommit = 0x2445;
constexpr std::uint64_t kIsoDate = 0x2429;
constexpr std::uint64_t kIsoTime = 0x242e;
constexpr std::uint64_t kReplaceAllowed = 0x241f;

constexpr int kPackageAbsent = -805;
constexpr int kEndOfRows = 100;
constexpr std::uint8_t kTrue = 0xf1;

/// Add spaces to a name.
std::string pad(std::string name, std::size_t size = kNameSize) {
  name.resize(std::max(name.size(), size), ' ');
  return name;
}

/// Return the cause of a problem with the password.
/// @param code  The parameter SECCHKCD.
std::string explain_security(std::uint64_t code) {
  switch (code) {
    case 0x01: return "The server does not accept a user ID and a password from this program.";
    case 0x0e: return "The password is expired. Sign on with a display session to change it.";
    case 0x0f: return "The password is not correct.";
    case 0x10: return "A password is necessary.";
    case 0x12: return "A user ID is necessary.";
    case 0x13: return "The user ID is not correct.";
    case 0x14: return "The user ID is not permitted to sign on.";
    default: return "The server did not accept the user ID and the password (code " + std::to_string(code) + ").";
  }
}

/// Return the cause of a reply that ends the connection.
std::string explain_reply(Ddm code) {
  switch (code) {
    case Ddm::DatabaseNotFound: return "The server does not have a database with this name.";
    case Ddm::DatabaseAccessFailed: return "The server could not open the database.";
    case Ddm::NotAuthorizedToDatabase: return "You do not have the authority for the database.";
    case Ddm::ManagerLevelConflict: return "The server has a version of DRDA that the program does not know.";
    default: {
      constexpr char kHex[] = "0123456789ABCDEF";
      const auto number = static_cast<unsigned>(code);
      std::string text = "The server stopped the work with reply X'";
      for (int shift = 12; shift >= 0; shift -= 4) {
        text += kHex[number >> shift & 15];
      }
      return text + "'.";
    }
  }
}

Bytes ebcdic(std::string_view text) { return CodePage::find(500)->encode(std::string(text)); }

}  // namespace

Database::Database(std::unique_ptr<Link> link, DatabaseLogin login) : link_(std::move(link)), login_(std::move(login)) {}

void Database::open() {
  reader_.clear();
  error_.clear();
  result_ = {};
  bound_ = query_open_ = false;
  state_ = State::Starting;
  step_ = Step::Attributes;
  sent_ = true;
  link_->open();
}

void Database::close() {
  link_->close();
  state_ = State::Closed;
}

void Database::fail(const std::string& cause) {
  link_->close();
  error_ = cause;
  state_ = State::Failed;
}

void Database::run(Clock::time_point now) {
  if (state_ == State::Closed || state_ == State::Failed) {
    return;
  }
  const bool was_open = link_->state() == LinkState::Open;
  const auto data = link_->poll();
  if (!was_open && link_->state() == LinkState::Open) {
    sign_on();
  }
  if (sent_ || !data.empty() || link_->unsent() != 0) {
    last_data_ = now;
    sent_ = false;
  }
  reader_.add(data);
  while (state_ == State::Starting || state_ == State::Busy) {
    const auto message = reader_.next();
    if (!message) {
      break;
    }
    on_message(*message);
    if (!message->more && (state_ == State::Starting || state_ == State::Busy)) {
      on_end_of_chain();
    }
  }
  if (state_ == State::Failed || state_ == State::Closed) {
    return;
  }
  if (reader_.failed()) {
    fail("The data from the server is not DRDA. Examine the port and the security.");
  } else if (link_->state() == LinkState::Failed || link_->state() == LinkState::Closed) {
    fail(link_->error().empty() ? "The server ended the connection." : link_->error());
  } else if (state_ != State::Ready && now - last_data_ > (state_ == State::Starting ? Clock::duration(kStartTime) : Clock::duration(kAnswerTime))) {
    fail("The server does not answer.");
  }
}

void Database::send(DdmWriter& chain) {
  link_->send(chain.take());
  sent_ = true;
}

/// Send the first chain of a statement.
void Database::start(Step step, DdmWriter& chain) {
  step_ = step;
  state_ = State::Busy;
  send(chain);
}

/// Tell the server about this program, and ask how to send the password.
void Database::sign_on() {
  Bytes levels;
  const auto level = [&levels](Ddm manager, int value) {
    append16(levels, static_cast<int>(manager));
    append16(levels, value);
  };
  level(Ddm::Agent, 7);
  level(Ddm::SqlManager, kOldestSqlLevel);
  level(Ddm::TcpManager, 5);
  level(Ddm::DatabaseManager, 7);
  level(Ddm::SecurityManager, 7);
  DdmWriter chain;
  chain.command(Ddm::ExchangeAttributes)
      .text(Ddm::ExternalName, kProgram)
      .text(Ddm::ServerName, kProgram)
      .text(Ddm::ServerRelease, login_.product)
      .bytes(Ddm::ManagerLevels, levels)
      .text(Ddm::ServerClass, kProgram);
  chain.command(Ddm::AccessSecurity)
      .number(Ddm::SecurityMechanism, kUserAndPassword, 2)
      .text(Ddm::Database, pad(login_.database));
  step_ = Step::Attributes;
  send(chain);
}

/// Send the password and open the database.
void Database::log_in() {
  const std::string database = pad(login_.database);
  DdmWriter chain;
  chain.command(Ddm::SecurityCheck)
      .number(Ddm::SecurityMechanism, kUserAndPassword, 2)
      .text(Ddm::Database, database)
      .text(Ddm::User, login_.user)
      .text(Ddm::Password, login_.password);
  // The token is a name for this connection: an address, a port and a time.
  Bytes token = ebcdic("G0000001.G001");
  const auto time = static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
  for (int shift = 40; shift >= 0; shift -= 8) {
    token.push_back(static_cast<std::uint8_t>(time >> shift));
  }
  chain.command(Ddm::AccessDatabase)
      .text(Ddm::Database, database)
      .number(Ddm::DatabaseAccessClass, static_cast<std::uint64_t>(Ddm::SqlManager), 2)
      .text(Ddm::ProductId, login_.product)
      .text(Ddm::TypeDefinition, kDrdaFormat)
      .bytes(Ddm::CorrelationToken, token);
  // All text that the program sends is Unicode.
  chain.begin(Ddm::TypeOverrides)
      .number(Ddm::SingleByteCcsid, 1208, 2)
      .number(Ddm::DoubleByteCcsid, 1200, 2)
      .number(Ddm::MixedByteCcsid, 1208, 2)
      .end();
  step_ = Step::Login;
  send(chain);
}

/// Add the name of the package and the number of a section.
/// @param section  The number, or zero for a parameter without it.
void Database::add_package(DdmWriter& out, int section) const {
  Bytes name = ebcdic(pad(login_.database) + pad(login_.collection) + pad(login_.package));
  append(name, ebcdic(kToken));
  if (section != 0) {
    append16(name, section);
  }
  out.bytes(section != 0 ? Ddm::PackageSection : Ddm::Package, name);
}

/// Add the object with the text of a statement.
void Database::add_sql(DdmWriter& out, const std::string& sql) const {
  Bytes data = {0x00};
  append16(data, static_cast<int>(sql.size() >> 16));
  append16(data, static_cast<int>(sql.size() & 0xffff));
  data.insert(data.end(), sql.begin(), sql.end());
  data.push_back(0xff);  // There is no text in the other code page.
  out.object(Ddm::SqlStatement).data(data);
}

void Database::add_query_block(DdmWriter& out) const {
  out.number(Ddm::QueryBlockSize, kQueryBlock, 4).number(Ddm::MoreBlocks, kMoreBlocks, 2);
}

void Database::execute(const std::string& sql) {
  kind_ = Kind::Execute;
  sql_ = sql;
  send_statement();
}

void Database::query(const std::string& sql, QueryListener& listener, bool rows) {
  kind_ = rows ? Kind::Query : Kind::Columns;
  sql_ = sql;
  listener_ = &listener;
  send_statement();
}

void Database::prepare(const std::string& sql, const std::vector<SqlColumn>& columns) {
  kind_ = Kind::Prepare;
  sql_ = sql;
  parameters_ = std::make_unique<DrdaParameters>(columns);
  send_statement();
}

/// Send the statement of the user. The function also sends it again after
/// the program made the package.
void Database::send_statement() {
  result_ = {};
  columns_.clear();
  rows_ = {};
  query_open_ = stop_query_ = false;
  DdmWriter chain;
  if (kind_ == Kind::Execute) {
    chain.command(Ddm::ExecuteImmediate);
    add_package(chain, kOtherSection);
    add_sql(chain, sql_);
    start(Step::Statement, chain);
    return;
  }
  const int section = kind_ == Kind::Prepare ? kOtherSection : kQuerySection;
  chain.command(Ddm::PrepareStatement);
  add_package(chain, section);
  if (kind_ != Kind::Prepare) {
    chain.number(Ddm::ReturnDescription, kTrue, 1);
  }
  add_sql(chain, sql_);
  if (kind_ == Kind::Query) {
    chain.command(Ddm::OpenQuery);
    add_package(chain, section);
    add_query_block(chain);
  }
  start(kind_ == Kind::Query ? Step::Query : Step::Statement, chain);
}

/// Make the package, with sections for statements that come later.
void Database::bind_package() {
  bound_ = true;
  result_ = {};
  DdmWriter chain;
  chain.command(Ddm::BeginBind);
  add_package(chain, 0);
  chain.number(Ddm::PackageReplace, kReplaceAllowed, 2)
      .number(Ddm::DateFormat, kIsoDate, 2)
      .number(Ddm::TimeFormat, kIsoTime, 2)
      .number(Ddm::PackageIsolation, kNoCommit, 2);
  chain.command(Ddm::EndBind);
  add_package(chain, 0);
  chain.number(Ddm::HighestSection, kLastSection, 2);
  chain.command(Ddm::Commit);
  start(Step::Bind, chain);
}

int Database::execute(const std::vector<SqlRow>& rows) {
  completed_ = 0;
  result_ = {};
  DdmWriter chain;
  for (const auto& row : rows) {
    Bytes values;
    if (const int column = parameters_->write(row, values); column >= 0) {
      return column;
    }
    chain.command(Ddm::ExecuteStatement);
    add_package(chain, kOtherSection);
    chain.object(Ddm::SqlData).bytes(Ddm::DataDescriptor, parameters_->descriptor()).bytes(Ddm::DataValues, values);
    ++completed_;
  }
  completed_ = 0;
  start(Step::Rows, chain);
  return -1;
}

void Database::commit() {
  result_ = {};
  DdmWriter chain;
  chain.command(Ddm::Commit);
  start(Step::Commit, chain);
}

/// Ask for more rows, or close the query.
void Database::continue_query() {
  DdmWriter chain;
  chain.command(stop_query_ ? Ddm::CloseQuery : Ddm::ContinueQuery);
  add_package(chain, kQuerySection);
  if (!stop_query_) {
    add_query_block(chain);
  }
  chain.number(Ddm::QueryInstance, query_, 8);
  start(stop_query_ ? Step::CloseQuery : Step::Query, chain);
}

void Database::on_message(const DdmMessage& message) {
  switch (message.code) {
    case Ddm::SqlState:
    case Ddm::SqlDescription:
      on_sql_state(message);
      break;
    case Ddm::TypeDefinition: {
      std::string name(message.data.begin(), message.data.end());
      environment_.set_name(name);
      break;
    }
    case Ddm::TypeOverrides:
      environment_.set_overrides(message.data);
      break;
    case Ddm::QueryDescription:
    case Ddm::QueryData:
      on_query_data(message);
      break;
    default:
      on_reply(message);
      break;
  }
}

/// Read a reply that is not data.
void Database::on_reply(const DdmMessage& message) {
  const DdmParameters values(message.data);
  switch (message.code) {
    case Ddm::ExchangeAttributesReply: {
      const auto levels = values.get(Ddm::ManagerLevels);
      for (std::size_t at = 0; at + 4 <= levels.size(); at += 4) {
        if (read16(levels, at) == static_cast<int>(Ddm::SqlManager) && read16(levels, at + 2) < kOldestSqlLevel) {
          fail(explain_reply(Ddm::ManagerLevelConflict));
        }
      }
      break;
    }
    case Ddm::AccessSecurityReply: {
      // The server repeats the mechanism, or gives a list of different ones.
      const auto mechanisms = values.get(Ddm::SecurityMechanism);
      bool found = false;
      for (std::size_t at = 0; at + 2 <= mechanisms.size(); at += 2) {
        found = found || read16(mechanisms, at) == static_cast<int>(kUserAndPassword);
      }
      if (!found) {
        fail("The server accepts a password only with security. Use TLS for the data transfer.");
      } else if (const auto code = values.number(Ddm::SecurityCheckCode); code != 0) {
        fail(explain_security(code));
      }
      break;
    }
    case Ddm::SecurityCheckReply:
      if (const auto code = values.number(Ddm::SecurityCheckCode); code != 0) {
        fail(explain_security(code));
      }
      break;
    case Ddm::AccessDatabaseReply: {
      server_ = values.text(Ddm::ProductId);
      if (!environment_.set_name(values.text(Ddm::TypeDefinition))) {
        fail("The server uses a format for data that the program does not know.");
      }
      environment_.set_overrides(values.get(Ddm::TypeOverrides));
      break;
    }
    case Ddm::OpenQueryReply:
      query_open_ = true;
      query_ = values.number(Ddm::QueryInstance);
      break;
    case Ddm::EndOfQuery:
      query_open_ = false;
      break;
    case Ddm::AbnormalEndOfWork:  // An object with the cause follows.
      query_open_ = false;
      canceled_ = true;
      break;
    case Ddm::EndOfWork:
    case Ddm::DatabaseUpdate:
    case Ddm::SqlError:           // An object with the cause follows.
    case Ddm::OpenQueryFailure:
    case Ddm::BeginBindError:
    case Ddm::ExternalData: break;
    default:
      // A reply with severity 8 or more is a problem for which there is no
      // SQL code.
      if (!result_.failed() && values.number(Ddm::SeverityCode) >= 8) {
        fail(explain_reply(message.code));
      }
      break;
  }
}

/// Read the result of a statement, and its columns.
void Database::on_sql_state(const DdmMessage& message) {
  DrdaCursor in(message.data, environment_);
  std::vector<SqlColumn> columns;
  const SqlResult result =
      message.code == Ddm::SqlState ? read_sql_result(in) : read_sql_columns(in, columns);
  if (in.failed()) {
    fail("The result from the server is not correct.");
    return;
  }
  if (step_ == Step::Login && result.failed()) {
    fail(result.message());
    return;
  }
  // The first error is the cause of the other ones.
  const int rows = result_.rows + (result.rows > 0 ? result.rows : 0);
  if (!result_.failed()) {
    result_ = result;
  }
  result_.rows = rows;
  if (step_ == Step::Rows && !result_.failed()) {
    ++completed_;
  }
  if (message.code == Ddm::SqlDescription && !result.failed()) {
    columns_ = std::move(columns);
    if (columns_.empty()) {
      result_.cause = "The statement is not a query.";
    } else if (listener_ != nullptr && !listener_->on_columns(columns_)) {
      stop_query_ = true;
    }
  }
}

/// Read the description or the rows of a query.
void Database::on_query_data(const DdmMessage& message) {
  if (stop_query_ || result_.failed()) {
    return;
  }
  if (message.code == Ddm::QueryDescription) {
    if (const std::string cause = rows_.describe(message.data, environment_, binary_ccsid_); !cause.empty()) {
      result_.cause = cause;
      stop_query_ = true;
    }
    return;
  }
  rows_.add(message.data);
  SqlResult state;
  while (rows_.next(row_, state)) {
    if (state.failed()) {
      result_ = state;
    }
    // A server can keep a query open at the end of the rows.
    if (state.failed() || state.code == kEndOfRows || (!row_.empty() && !listener_->on_row(row_))) {
      stop_query_ = true;
      return;
    }
  }
}

void Database::on_end_of_chain() {
  switch (step_) {
    case Step::Attributes:
      log_in();
      return;
    case Step::Login:
      finish();
      return;
    case Step::Query:
      if (result_.code == kPackageAbsent && !bound_) {
        bind_package();
      } else if (query_open_) {
        continue_query();
      } else {
        finish();
      }
      return;
    case Step::Statement:
      if (result_.code == kPackageAbsent && !bound_) {
        bind_package();
      } else {
        finish();
      }
      return;
    case Step::Bind:
      if (result_.failed()) {
        finish();
      } else {
        send_statement();
      }
      return;
    case Step::CloseQuery:
    case Step::Rows:
    case Step::Commit:
      finish();
      return;
  }
}

/// End the work on a statement.
void Database::finish() {
  if (canceled_ && !result_.failed()) {
    result_.cause = "The server canceled the changes.";
  }
  canceled_ = false;
  query_open_ = false;
  state_ = State::Ready;
}

}  // namespace openpcomm
