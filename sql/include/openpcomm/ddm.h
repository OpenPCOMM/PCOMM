// SPDX-License-Identifier: AGPL-3.0-only
// The messages of Distributed Data Management, which carry DRDA. Refer to
// "DRDA, Version 4, Volume 3" of The Open Group.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The names of commands, objects, replies and parameters that the program
/// uses. The values are the code points of the standard.
enum class Ddm : std::uint16_t {
  // Commands.
  ExchangeAttributes = 0x1041,
  AccessSecurity = 0x106d,
  SecurityCheck = 0x106e,
  AccessDatabase = 0x2001,
  BeginBind = 0x2002,
  CloseQuery = 0x2005,
  ContinueQuery = 0x2006,
  EndBind = 0x2009,
  ExecuteImmediate = 0x200a,
  ExecuteStatement = 0x200b,
  OpenQuery = 0x200c,
  PrepareStatement = 0x200d,
  Commit = 0x200e,
  Rollback = 0x200f,
  // Objects.
  SqlStatement = 0x2414,
  SqlData = 0x2412,
  SqlState = 0x2408,
  SqlDescription = 0x2411,
  QueryDescription = 0x241a,
  QueryData = 0x241b,
  ExternalData = 0x146c,
  DataDescriptor = 0x0010,
  DataValues = 0x147a,
  // Replies.
  ExchangeAttributesReply = 0x1443,
  AccessSecurityReply = 0x14ac,
  SecurityCheckReply = 0x1219,
  AccessDatabaseReply = 0x2201,
  OpenQueryReply = 0x2205,
  EndOfQuery = 0x220b,
  EndOfWork = 0x220c,
  AbnormalEndOfWork = 0x220d,
  DatabaseUpdate = 0x2218,
  SqlError = 0x2213,
  OpenQueryFailure = 0x2212,
  BeginBindError = 0x2208,
  DatabaseNotFound = 0x2211,
  DatabaseAccessFailed = 0x221a,
  NotAuthorizedToDatabase = 0x22cb,
  ManagerLevelConflict = 0x1210,
  // Parameters.
  SeverityCode = 0x1149,
  ExternalName = 0x115e,
  ServerName = 0x116d,
  ServerClass = 0x1147,
  ServerRelease = 0x115a,
  ManagerLevels = 0x1404,
  SecurityMechanism = 0x11a2,
  SecurityCheckCode = 0x11a4,
  User = 0x11a0,
  Password = 0x11a1,
  Database = 0x2110,
  DatabaseAccessClass = 0x210f,
  ProductId = 0x112e,
  TypeDefinition = 0x002f,
  TypeOverrides = 0x0035,
  SingleByteCcsid = 0x119c,
  DoubleByteCcsid = 0x119d,
  MixedByteCcsid = 0x119e,
  CorrelationToken = 0x2135,
  Package = 0x2112,
  PackageSection = 0x2113,
  PackageIsolation = 0x2124,
  PackageReplace = 0x211c,
  DateFormat = 0x2122,
  TimeFormat = 0x2123,
  HighestSection = 0x2127,
  ReturnDescription = 0x2116,
  QueryBlockSize = 0x2114,
  MoreBlocks = 0x2141,
  QueryInstance = 0x215b,
  // Managers, for the levels of the two programs.
  Agent = 0x1403,
  SqlManager = 0x2407,
  TcpManager = 0x1474,
  DatabaseManager = 0x240f,
  SecurityManager = 0x1440,
};

/// Makes a chain of commands and their objects. The server gets the chain
/// as one unit.
class DdmWriter {
 public:
  /// Start a command.
  DdmWriter& command(Ddm code);
  /// Start an object that belongs to the last command.
  DdmWriter& object(Ddm code);
  /// Add a parameter with bytes.
  DdmWriter& bytes(Ddm code, ByteView value);
  /// Add a parameter with a number.
  /// @param size  The number of bytes: 1, 2, 4 or 8.
  DdmWriter& number(Ddm code, std::uint64_t value, int size);
  /// Add a parameter with text in the code page of DDM, which is CCSID 500.
  DdmWriter& text(Ddm code, std::string_view value);
  /// Start a parameter that contains other parameters.
  DdmWriter& begin(Ddm code);
  /// End the parameter that begin() started.
  DdmWriter& end();
  /// Add data without a code.
  DdmWriter& data(ByteView value);

  /// End the chain and return its bytes. The object is then empty.
  Bytes take();

 private:
  void start(Ddm code, int type);
  void finish_message();
  void put_length(std::size_t at);

  Bytes out_;
  std::size_t message_ = 0;     ///< Where the last message starts.
  std::size_t begun_ = 0;       ///< Where the parameter of begin() starts.
  std::uint16_t number_ = 0;    ///< The number of the last command.
};

/// One message from the server, without its headers.
struct DdmMessage {
  Ddm code{};
  Bytes data;
  bool more = false;  ///< True if a different message of the chain follows.
};

/// Finds the messages in the data from the server. A message can come in
/// parts of any size.
class DdmReader {
 public:
  /// Add data from the connection.
  void add(ByteView data) { append(buffer_, data); }
  /// Return the next complete message.
  /// @return No value if more data is necessary, or after an error.
  std::optional<DdmMessage> next();
  /// Return true if the data is not DDM.
  bool failed() const { return failed_; }
  /// Forget all data.
  void clear() { *this = {}; }

 private:
  std::optional<Bytes> take_segments(std::size_t& used) const;

  Bytes buffer_;
  std::size_t at_ = 0;
  bool failed_ = false;
};

/// The parameters of a reply.
class DdmParameters {
 public:
  /// Read the parameters. Data that is not correct ends the list.
  explicit DdmParameters(ByteView data);
  /// Return the bytes of a parameter, or an empty list.
  ByteView get(Ddm code) const;
  /// Return true if the reply has the parameter.
  bool has(Ddm code) const { return values_.contains(code); }
  /// Return a parameter as a number, high byte first, or zero.
  std::uint64_t number(Ddm code) const;
  /// Return a parameter with text in CCSID 500, without spaces at the end.
  std::string text(Ddm code) const;

 private:
  std::map<Ddm, ByteView> values_;
};

}  // namespace openpcomm
