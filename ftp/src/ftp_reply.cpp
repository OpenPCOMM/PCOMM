// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ftp_reply.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace openpcomm {

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

/// Return the code at the start of a line, or 0 if there is none.
int code_of(const std::string& line) {
  if (line.size() < 3 || line[0] < '1' || line[0] > '5' || !is_digit(line[1]) || !is_digit(line[2]) ||
      (line.size() > 3 && line[3] != ' ' && line[3] != '-')) {
    return 0;
  }
  return (line[0] - '0') * 100 + (line[1] - '0') * 10 + line[2] - '0';
}

}  // namespace

std::string FtpReply::text() const {
  const auto found = std::find_if(lines.rbegin(), lines.rend(), [](const std::string& line) { return !line.empty(); });
  return found == lines.rend() ? std::string() : *found;
}

void FtpReplyReader::add(ByteView data) { input_.append(data.begin(), data.end()); }

std::optional<FtpReply> FtpReplyReader::next() {
  for (auto end = input_.find('\n'); !failed_ && end != std::string::npos; end = input_.find('\n')) {
    std::string line = input_.substr(0, end);
    input_.erase(0, end + 1);
    while (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const int code = code_of(line);
    if (reply_.code == 0) {
      if (code == 0) {
        failed_ = !line.empty();  // Some hosts send an empty line.
        continue;
      }
      reply_.code = code;
      reply_.lines.push_back(line.substr(std::min<std::size_t>(4, line.size())));
      if (line.size() > 3 && line[3] == '-') {
        continue;
      }
      return std::exchange(reply_, {});
    }
    // The last line has the same code and a space.
    const bool last = code == reply_.code && (line.size() == 3 || line[3] == ' ');
    reply_.lines.push_back(code == reply_.code ? line.substr(std::min<std::size_t>(4, line.size())) : line);
    if (last) {
      return std::exchange(reply_, {});
    }
  }
  failed_ = failed_ || input_.size() > kMaxLine;
  return std::nullopt;
}

int epsv_port(const std::string& text) {
  // The form is (|||port|). Each character can be the separator.
  const auto open = text.find('(');
  if (open == std::string::npos || open + 5 >= text.size()) {
    return 0;
  }
  const char separator = text[open + 1];
  int port = 0;
  const auto result = std::from_chars(text.data() + open + 4, text.data() + text.size(), port);
  const bool good = text[open + 2] == separator && text[open + 3] == separator && result.ec == std::errc() &&
                    result.ptr != text.data() + text.size() && *result.ptr == separator;
  return good && port > 0 && port < 65536 ? port : 0;
}

int pasv_port(const std::string& text) {
  // Some hosts do not put the six numbers in parentheses.
  for (std::size_t at = 0; at < text.size(); ++at) {
    if (!is_digit(text[at]) || (at > 0 && is_digit(text[at - 1]))) {
      continue;
    }
    int values[6];
    std::size_t place = at;
    int count = 0;
    for (; count < 6; ++count) {
      const auto result = std::from_chars(text.data() + place, text.data() + text.size(), values[count]);
      if (result.ec != std::errc() || values[count] > 255) {
        break;
      }
      place = static_cast<std::size_t>(result.ptr - text.data());
      if (count < 5 && (place >= text.size() || text[place++] != ',')) {
        break;
      }
    }
    if (count == 6) {
      return values[4] * 256 + values[5];
    }
  }
  return 0;
}

std::string quoted_path(const std::string& text) {
  std::string out;
  const auto open = text.find('"');
  for (std::size_t at = open + 1; open != std::string::npos && at < text.size(); ++at) {
    if (text[at] == '"') {
      if (at + 1 >= text.size() || text[at + 1] != '"') {
        return out;
      }
      ++at;  // Two quotation marks are one character of the path.
    }
    out += text[at];
  }
  return open == std::string::npos ? std::string() : out;
}

}  // namespace openpcomm
