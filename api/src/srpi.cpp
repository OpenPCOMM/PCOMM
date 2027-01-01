// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/srpi.h"

#include <algorithm>

#include "openpcomm/ascii.h"

namespace openpcomm {

namespace {

/// Return true if the name of a server has only the permitted characters.
bool is_server(std::string_view name) {
  constexpr std::size_t kSize = 8;
  const std::size_t length = std::min(name.find(' '), name.size());
  const auto is_good = [](char c) {
    const char small = ascii::lower(c);
    return (small >= 'a' && small <= 'z') || (c >= '0' && c <= '9') || c == '$' || c == '#' || c == '@';
  };
  return name.size() == kSize && length > 0 && std::ranges::all_of(name.substr(0, length), is_good) &&
         name.find_first_not_of(' ', length) == std::string_view::npos;
}

}  // namespace

std::uint32_t route_srpi(ApiClient& client, std::string_view server) {
  if (!is_server(server)) {
    return kSrpiBadServer;
  }
  const ApiReply reply = client.send(ApiOperation::List);
  if (reply.result == ApiResult::NoEmulator) {
    return kSrpiNoEmulator;
  }
  std::uint32_t code = kSrpiNoSession;
  for (const ApiSession& session : client.sessions()) {
    if (session.type != SessionType::Display3270 || !session.connected || !session.permitted) {
      continue;
    }
    if (client.progress(session.letter).state != ApiProgress::State::Running) {
      return kSrpiNotStarted;
    }
    code = kSrpiTransferRuns;
  }
  return code;
}

}  // namespace openpcomm
