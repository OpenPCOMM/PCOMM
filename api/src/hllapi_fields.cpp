// SPDX-License-Identifier: AGPL-3.0-only
// The functions of EHLLAPI for structured fields of a 3270 host.
#include <algorithm>

#include "hllapi_data.h"
#include "openpcomm/auxiliary_devices.h"

namespace openpcomm {

using namespace hllapi_code;
using namespace std::chrono_literals;

namespace {

constexpr int kRead = 126, kWrite = 127;
constexpr std::size_t kBufferHeader = 8;  ///< The bytes before the fields in a buffer.
constexpr std::size_t kLargestBuffer = 0xff00;

/// The places of the data for Read and Write Structured Fields.
constexpr HllapiPlace kMode = {2, 5}, kDevice = {3, 7}, kBuffer = {5, 9}, kRequest = {9, 13}, kNotice = {11, 17};

/// Return the code for the result of a request about structured fields.
int field_code(ApiResult result) {
  return result == ApiResult::Closed || result == ApiResult::NotOpen ? static_cast<int>(kLostContact) : hllapi_code_of(result);
}

/// Return the number in two bytes of a buffer, with the low byte first.
std::size_t word_at(const std::uint8_t* data) { return data[0] | data[1] << 8; }

}  // namespace

/// Return a buffer of Allocate Communications Buffer.
/// @param size  Gets the size.
/// @return A null pointer if the program did not allocate it.
std::uint8_t* Hllapi::buffer(std::uint32_t address, std::size_t& size) {
  const auto found = buffers_.find(address);
  size = found == buffers_.end() ? 0 : found->second;
  return found == buffers_.end() ? nullptr : system_.memory(address);
}

int Hllapi::open_fields(Call& call) {
  if (enhanced() ? call.length != 16 : call.length != 7 && call.length != 11) {
    return kParameter;
  }
  Data data(call.data, enhanced());
  std::uint8_t* const memory = system_.memory(data.dword({2, 5}));
  const char session = session_of(data);
  if (memory == nullptr) {
    return kParameter;
  }
  const std::size_t size = memory[0] << 8 | memory[1];
  const ApiReply reply = client_.send(ApiRequest{.operation = ApiOperation::OpenFields, .session = session,
                                                 .data = Bytes(memory, memory + size)});
  if (reply.result != ApiResult::Ok) {
    return reply.result == ApiResult::InUse ? static_cast<int>(kOneDevice) : hllapi_code_of(reply.result);
  }
  std::ranges::copy(reply.data, memory);  // The reply now has the ID.
  data.set_word({6, 9}, reply.number);
  devices_.insert({session, reply.number});
  return kOk;
}

int Hllapi::close_fields(Call& call) {
  if (call.length != (enhanced() ? 8 : 3)) {
    return kParameter;
  }
  const Data data(call.data, enhanced());
  const char session = session_of(data);
  const int device = data.word({2, 5});
  const ApiReply reply = client_.send(ApiOperation::CloseFields, session, device);
  if (devices_.erase({session, device}) == 0) {
    return reply.result == ApiResult::NotOpen ? static_cast<int>(kParameter) : hllapi_code_of(reply.result);
  }
  return reply.number > 0 ? static_cast<int>(kRequestsLost) : hllapi_code_of(reply.result);
}

int Hllapi::query_buffer(Call& call) {
  if (call.length != (enhanced() ? 20 : 9)) {
    return kParameter;
  }
  Data data(call.data, enhanced());
  ApiResult result = ApiResult::Ok;
  const auto session = client_.describe(session_of(data), &result);
  if (!session) {
    return hllapi_code_of(result);
  }
  if (session->type != SessionType::Display3270) {
    return kNotSupported;
  }
  constexpr std::uint32_t kGoodSize = 8192;
  data.set_value({2, 5}, kGoodSize);
  data.set_value({4, 9}, kLargestBuffer);
  data.set_value({6, 13}, kGoodSize);
  data.set_value({8, 17}, kLargestBuffer);
  return kOk;
}

int Hllapi::allocate_buffer(Call& call) {
  if (call.length != (enhanced() ? 8 : 6)) {
    return kParameter;
  }
  constexpr std::size_t kMostBuffers = 10;
  Data data(call.data, enhanced());
  const std::uint32_t size = data.value({1, 1});
  if (size == 0 || size > kLargestBuffer) {
    return kParameter;
  }
  const std::uint32_t address = buffers_.size() < kMostBuffers ? system_.allocate(size) : 0;
  if (address == 0) {
    return kUnavailable;
  }
  buffers_[address] = size;
  data.set_dword({3, 5}, address);
  return kOk;
}

int Hllapi::free_buffer(Call& call) {
  if (call.length != (enhanced() ? 8 : 6)) {
    return kParameter;
  }
  const std::uint32_t address = Data(call.data, enhanced()).dword({3, 5});
  if (!buffers_.contains(address)) {
    return kParameter;
  }
  if (std::ranges::count(requests_, address, &FieldRequest::buffer) > 0) {
    return kBufferInUse;
  }
  buffers_.erase(address);
  system_.release(address);
  return kOk;
}

/// Move the structured fields of a request.
/// @return The return code, or Not Complete if the host sent no data.
int Hllapi::transfer_fields(const FieldRequest& request) {
  std::size_t size = 0;
  std::uint8_t* const memory = buffer(request.buffer, size);
  if (memory == nullptr || size < kBufferHeader) {
    return kParameter;
  }
  constexpr int kLengthPlace = 2, kSizePlace = 4;
  if (request.function == kWrite) {
    const std::size_t length = word_at(memory + kLengthPlace);
    if (length == 0 || length + kBufferHeader > size) {
      return kParameter;
    }
    const std::uint8_t* const start = memory + kBufferHeader;
    return field_code(client_.send(ApiRequest{.operation = ApiOperation::SendFields, .session = request.session,
                                              .numbers = {request.device}, .data = Bytes(start, start + length)}).result);
  }
  const std::size_t space = std::min(word_at(memory + kSizePlace), size);
  const int largest = static_cast<int>(std::max(space, kBufferHeader) - kBufferHeader);
  const ApiReply reply = client_.send(ApiOperation::TakeFields, request.session, request.device, request.number, largest);
  if (reply.result == ApiResult::Empty) {
    return kNotComplete;
  }
  if (reply.result != ApiResult::Ok) {
    return field_code(reply.result);
  }
  if (static_cast<int>(reply.data.size()) > largest) {
    return kParameter;
  }
  memory[kLengthPlace] = static_cast<std::uint8_t>(reply.data.size());
  memory[kLengthPlace + 1] = static_cast<std::uint8_t>(reply.data.size() >> 8);
  std::ranges::copy(reply.data, memory + kBufferHeader);
  return kOk;
}

int Hllapi::read_fields(Call& call) { return start_fields(call, kRead); }
int Hllapi::write_fields(Call& call) { return start_fields(call, kWrite); }

/// Do a read or a write, or start it if the program does not wait.
int Hllapi::start_fields(Call& call, int function) {
  const bool good_length = enhanced() ? call.length == 20 : call.length == 8 || call.length == 10 || call.length == 14;
  Data data(call.data, enhanced());
  const char mode = data.letter(kMode);
  if (!good_length || (mode != 'S' && mode != 'A' && mode != 'M') || (!enhanced() && mode != 'S' && call.length < 14)) {
    return kParameter;
  }
  FieldRequest request;
  request.function = function;
  request.session = session_of(data);
  request.device = data.word(kDevice);
  request.buffer = data.dword(kBuffer);
  if (!devices_.contains({request.session, request.device})) {
    return kNotConnected;
  }
  if (mode == 'S') {
    int code = kOk;
    client_.wait(std::nullopt, [&] {
      code = transfer_fields(request);
      return code != kNotComplete;
    });
    return code;
  }

  constexpr std::size_t kMostRequests = 20;
  std::size_t size = 0;
  if (requests_.size() >= kMostRequests) {
    return kUnavailable;
  }
  if (buffer(request.buffer, size) == nullptr) {
    return kParameter;
  }
  request.number = next_request_;
  next_request_ = next_request_ % 0x7fff + 1;
  request.data = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(call.data));
  request.length = call.length;
  ApiNotice notice;
  int task = 0;
  if (mode == 'M') {
    task = next_task_++;
    notice = {ApiNotice::Kind::Message, data.value(kNotice), system_.message(), static_cast<std::uint64_t>(task),
              static_cast<std::uint16_t>(function), {}};
  } else if (enhanced()) {
    HllapiSystem::Event event = system_.make_event();
    request.event = event.handle;
    notice.kind = ApiNotice::Kind::Event;
    notice.event = std::move(event.name);
  }
  if (function == kWrite) {
    request.code = transfer_fields(request);
    if (mode == 'M') {
      system_.post(notice.window, notice.message, notice.parameter, static_cast<std::uint32_t>(request.code) << 16 | kWrite);
    } else if (request.event != 0) {
      system_.signal_event(request.event);
    }
  } else {
    const ApiResult result = client_.send(ApiRequest{.operation = ApiOperation::ReadFields, .session = request.session,
                                                     .numbers = {request.device, request.number}, .data = to_bytes(notice)}).result;
    if (result != ApiResult::Ok) {
      if (request.event != 0) {
        system_.close_event(request.event);
      }
      return field_code(result);
    }
  }
  data.set_word(kRequest, request.number);
  if (task != 0) {
    data.set_word(kNotice, task);
  } else if (request.event != 0) {
    data.set_dword(kNotice, request.event);
  }
  requests_.push_back(request);
  return kOk;
}

int Hllapi::complete_request(Call& call) {
  Data data(call.data, enhanced());
  const char mode = data.letter({2, 5}), session = data.letter({1, 1});
  if (call.length != (enhanced() ? 24 : 14) || (mode != 'N' && mode != 'W')) {
    return kParameter;
  }
  const int number = data.word({3, 9});
  const bool all_sessions = session == ' ' || session == '\0';
  int code = kNoRequest;
  client_.wait(mode == 'W' ? std::nullopt : std::optional(0ms), [&] {
    code = kNoRequest;
    for (std::size_t i = 0; i < requests_.size(); ++i) {
      const FieldRequest request = requests_[i];
      if ((number != 0 && request.number != number) || (!all_sessions && request.session != session)) {
        continue;
      }
      const int result = request.function == kWrite ? request.code : transfer_fields(request);
      code = kNotComplete;
      if (result == kNotComplete) {
        continue;
      }
      requests_.erase(requests_.begin() + static_cast<std::ptrdiff_t>(i));
      if (request.event != 0) {
        system_.close_event(request.event);
      }
      data.set_word({3, 9}, request.number);
      data.set_word({5, 11}, request.function);
      data.set_dword({7, 13}, request.data);
      data.set_value({11, 17}, static_cast<std::uint32_t>(request.length));
      data.set_value({13, 21}, static_cast<std::uint32_t>(result));
      code = kOk;
      return true;
    }
    return code == kNoRequest;
  });
  return code;
}

/// Forget the requests for a session.
void Hllapi::drop_requests(char session) {
  std::erase_if(requests_, [&](const FieldRequest& request) {
    if (request.session == session && request.event != 0) {
      system_.close_event(request.event);
    }
    return request.session == session;
  });
}

}  // namespace openpcomm
