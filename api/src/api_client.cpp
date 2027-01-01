// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/api_client.h"

namespace openpcomm {

ApiReply ApiClient::send(ApiRequest request) {
  request.client = client_;
  const Bytes data = to_bytes(std::move(request));
  for (;;) {
    const auto answer = transport_.call(data);
    if (!answer) {
      return {ApiResult::NoEmulator};
    }
    auto reply = from_bytes<ApiReply>(*answer);
    if (!reply) {
      return {ApiResult::Failed};
    }
    if (reply->result != ApiResult::Queued || transport_.stopped()) {
      return std::move(*reply);
    }
    transport_.sleep(kPause);
  }
}

ApiReply ApiClient::send(ApiOperation operation, char session, int first, int second, int third,
                         const std::string& text) {
  return send(ApiRequest{.operation = operation, .session = session, .numbers = {first, second, third}, .text = text});
}

/// Get an object.
/// @param operation  The request that returns it.
/// @param result     Gets the result, if it is not a null pointer.
template <typename T>
std::optional<T> ApiClient::get(ApiOperation operation, char session, ApiResult* result) {
  const ApiReply reply = send(operation, session);
  if (result != nullptr) {
    *result = reply.result;
  }
  return reply.result == ApiResult::Ok ? from_bytes<T>(reply.data) : std::nullopt;
}

std::vector<ApiSession> ApiClient::sessions() {
  const ApiReply reply = send(ApiOperation::List);
  std::vector<ApiSession> out;
  Archive archive(reply.data);
  if (!reply.data.empty()) {
    archive.list(out, [&](ApiSession& item) { item.archive(archive); });
  }
  return out;
}

std::optional<ApiSession> ApiClient::describe(char session, ApiResult* result) {
  return get<ApiSession>(ApiOperation::Describe, session, result);
}

std::optional<ApiView> ApiClient::look(char session, ApiResult* result) {
  return get<ApiView>(ApiOperation::Look, session, result);
}

std::optional<ApiWindow> ApiClient::window(char session, ApiResult* result) {
  return get<ApiWindow>(ApiOperation::GetWindow, session, result);
}

ApiResult ApiClient::set_window(char session, const ApiWindow& window) {
  return send(ApiRequest{.operation = ApiOperation::SetWindow, .session = session, .data = to_bytes(window)}).result;
}

ApiProgress ApiClient::progress(char session) {
  return get<ApiProgress>(ApiOperation::Progress, session, nullptr).value_or(ApiProgress{});
}

ApiReply ApiClient::press(char session, const std::vector<std::uint32_t>& codes) {
  Archive archive;
  auto list = codes;
  archive.list(list);
  return send(ApiRequest{.operation = ApiOperation::Press, .session = session, .data = archive.take()});
}

ApiReply ApiClient::press_all(char session, std::vector<std::uint32_t> codes, std::chrono::milliseconds limit) {
  ApiReply reply;
  int done = 0;
  wait(limit, [&] {
    reply = press(session, codes);
    done += reply.number;
    codes.erase(codes.begin(), codes.begin() + reply.number);
    return reply.result != ApiResult::Busy;
  });
  reply.number = done;
  return reply;
}

ApiResult ApiClient::watch(char session, ApiWatch watch, int options, bool all, const ApiNotice& notice) {
  return send(ApiRequest{.operation = ApiOperation::Watch,
                         .session = session,
                         .numbers = {static_cast<int>(watch), options, all ? 1 : 0},
                         .data = to_bytes(notice)})
      .result;
}

}  // namespace openpcomm
