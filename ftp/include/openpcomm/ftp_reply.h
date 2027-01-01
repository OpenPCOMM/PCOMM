// SPDX-License-Identifier: AGPL-3.0-only
// The answers of an FTP host (RFC 959).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// One answer. It can have more than one line.
struct FtpReply {
  int code = 0;
  std::vector<std::string> lines;  ///< The lines without the code.

  /// Return true if the host continues, and a different answer follows.
  bool preliminary() const { return code / 100 == 1; }
  /// Return true if the command is complete.
  bool good() const { return code / 100 == 2; }
  /// Return true if the host needs one more command.
  bool intermediate() const { return code / 100 == 3; }
  /// Return the last line that has text.
  std::string text() const;
};

/// Finds the answers in the bytes of the host.
class FtpReplyReader {
 public:
  /// Add bytes from the host.
  void add(ByteView data);
  /// Return the next complete answer.
  std::optional<FtpReply> next();
  /// Return true if the data is not FTP.
  bool failed() const { return failed_; }

 private:
  /// The longest line. More data without the end of a line is not FTP.
  static constexpr std::size_t kMaxLine = 65536;

  std::string input_;
  FtpReply reply_;  ///< The answer that is not complete yet.
  bool failed_ = false;
};

/// Return the port in the answer 229 of the command EPSV (RFC 2428).
/// @return 0 if the answer is not correct.
int epsv_port(const std::string& text);
/// Return the port in the answer 227 of the command PASV.
/// @return 0 if the answer is not correct.
int pasv_port(const std::string& text);
/// Return the path between the quotation marks of the answer 257.
std::string quoted_path(const std::string& text);

}  // namespace openpcomm
